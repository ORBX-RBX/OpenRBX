#define NOMINMAX
#define WIN32_LEAN_AND_MEAN

#include <windows.h>
#include <bcrypt.h>
#include <commctrl.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <winhttp.h>

#include <nlohmann/json.hpp>

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

namespace fs = std::filesystem;
using json = nlohmann::json;

namespace {

constexpr wchar_t kAppClass[] = L"VentusManagerWnd";
constexpr wchar_t kDefaultPortalHost[] = L"rbx.tiruse.uk";
constexpr wchar_t kDefaultBaseUrl[] = L"https://rbx.tiruse.uk";
constexpr wchar_t kManifestPath[] = L"/api/client/manifest.json";

constexpr int IDC_EDIT_CONTENT = 101;
constexpr int IDC_BTN_BROWSE = 102;
constexpr int IDC_BTN_INSTALL = 103;
constexpr int IDC_BTN_VERIFY = 104;
constexpr int IDC_BTN_CHECK_UPDATE = 105;
constexpr int IDC_PROGRESS = 106;
constexpr int IDC_LOG = 107;
constexpr int IDC_LBL_STATUS = 108;
constexpr int IDC_LBL_VERSION = 109;

constexpr UINT WM_APP_LOG = WM_APP + 1;
constexpr UINT WM_APP_PROGRESS = WM_APP + 2;
constexpr UINT WM_APP_STATUS = WM_APP + 3;
constexpr UINT WM_APP_VERSION = WM_APP + 4;
constexpr UINT WM_APP_DONE = WM_APP + 5;
constexpr UINT WM_APP_CLOSE = WM_APP + 6;

struct AppState
{
	HWND hwnd = nullptr;
	HWND editContent = nullptr;
	HWND btnBrowse = nullptr;
	HWND btnInstall = nullptr;
	HWND btnVerify = nullptr;
	HWND btnCheckUpdate = nullptr;
	HWND progress = nullptr;
	HWND logBox = nullptr;
	HWND lblStatus = nullptr;
	HWND lblVersion = nullptr;
	HFONT fontNormal = nullptr;
	HFONT fontBold = nullptr;
	HFONT fontTitle = nullptr;
	std::wstring launchUri;
	std::atomic<bool> busy{false};
	std::thread worker;
};

AppState g_app;

std::wstring utf8ToWide(const std::string& s)
{
	if (s.empty()) {
		return {};
	}
	int len = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
	std::wstring out(len, L'\0');
	MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), len);
	return out;
}

std::string wideToUtf8(const std::wstring& s)
{
	if (s.empty()) {
		return {};
	}
	int len = WideCharToMultiByte(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0, nullptr, nullptr);
	std::string out(len, '\0');
	WideCharToMultiByte(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), len, nullptr, nullptr);
	return out;
}

void postString(UINT msg, const std::wstring& text)
{
	if (!g_app.hwnd) {
		return;
	}
	auto* copy = new std::wstring(text);
	PostMessageW(g_app.hwnd, msg, 0, reinterpret_cast<LPARAM>(copy));
}

void logLine(const std::wstring& text)
{
	postString(WM_APP_LOG, text);
}

void setStatusText(const std::wstring& text)
{
	postString(WM_APP_STATUS, text);
}

void setVersionText(const std::wstring& text)
{
	postString(WM_APP_VERSION, text);
}

void setProgress(int percent)
{
	if (g_app.hwnd) {
		PostMessageW(g_app.hwnd, WM_APP_PROGRESS, static_cast<WPARAM>(std::clamp(percent, 0, 100)), 0);
	}
}

fs::path getInstallDir()
{
	wchar_t* localAppData = nullptr;
	if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &localAppData)) && localAppData) {
		fs::path p = fs::path(localAppData) / L"Ventus";
		CoTaskMemFree(localAppData);
		return p;
	}
	return fs::path(L"C:\\Ventus");
}

fs::path getSelfExePath()
{
	wchar_t buf[MAX_PATH] = {};
	DWORD len = GetModuleFileNameW(nullptr, buf, MAX_PATH);
	return fs::path(std::wstring(buf, len));
}

bool isValidContentDir(const fs::path& dir)
{
	std::error_code ec;
	if (!fs::is_directory(dir, ec)) {
		return false;
	}
	return fs::is_regular_file(dir / L"fonts" / L"character.rbxm", ec) ||
		   fs::is_regular_file(dir / L"textures" / L"surfaces.png", ec);
}

fs::path resolveContentDir(const fs::path& candidate)
{
	if (candidate.empty()) {
		return {};
	}
	if (isValidContentDir(candidate)) {
		return candidate;
	}
	if (isValidContentDir(candidate / L"content")) {
		return candidate / L"content";
	}
	if (isValidContentDir(candidate / L"contents")) {
		return candidate / L"contents";
	}
	return {};
}

fs::path detectInitialContentDir()
{
	const fs::path installContent = getInstallDir() / L"content";
	if (isValidContentDir(installContent)) {
		return installContent;
	}
	const fs::path exeDir = getSelfExePath().parent_path();
	if (isValidContentDir(exeDir)) {
		return exeDir;
	}
	for (const fs::path& probe : {
			 exeDir / L"content",
			 exeDir / L"contents",
			 exeDir.parent_path() / L"content",
			 exeDir.parent_path() / L"contents",
		 }) {
		if (isValidContentDir(probe)) {
			return probe;
		}
	}
	if (isValidContentDir(L"C:\\OpenRBX\\build\\content")) {
		return L"C:\\OpenRBX\\build\\content";
	}
	return {};
}

std::string sha256File(const fs::path& filePath)
{
	std::ifstream file(filePath, std::ios::binary);
	if (!file) {
		return {};
	}

	BCRYPT_ALG_HANDLE alg = nullptr;
	BCRYPT_HASH_HANDLE hash = nullptr;
	if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr, 0) != 0) {
		return {};
	}

	DWORD hashObjSize = 0;
	DWORD cbData = 0;
	DWORD hashLen = 0;
	BCryptGetProperty(alg, BCRYPT_OBJECT_LENGTH, reinterpret_cast<PUCHAR>(&hashObjSize), sizeof(DWORD), &cbData, 0);
	BCryptGetProperty(alg, BCRYPT_HASH_LENGTH, reinterpret_cast<PUCHAR>(&hashLen), sizeof(DWORD), &cbData, 0);

	std::vector<UCHAR> hashObj(hashObjSize);
	std::vector<UCHAR> digest(hashLen);

	if (BCryptCreateHash(alg, &hash, hashObj.data(), hashObjSize, nullptr, 0, 0) != 0) {
		BCryptCloseAlgorithmProvider(alg, 0);
		return {};
	}

	std::vector<char> buf(65536);
	while (file) {
		file.read(buf.data(), static_cast<std::streamsize>(buf.size()));
		std::streamsize got = file.gcount();
		if (got > 0) {
			BCryptHashData(hash, reinterpret_cast<PUCHAR>(buf.data()), static_cast<ULONG>(got), 0);
		}
	}

	BCryptFinishHash(hash, digest.data(), hashLen, 0);
	BCryptDestroyHash(hash);
	BCryptCloseAlgorithmProvider(alg, 0);

	std::ostringstream oss;
	oss << std::hex << std::setfill('0');
	for (UCHAR b : digest) {
		oss << std::setw(2) << static_cast<int>(b);
	}
	return oss.str();
}

struct ParsedUrl
{
	bool https = true;
	std::wstring host;
	INTERNET_PORT port = INTERNET_DEFAULT_HTTPS_PORT;
	std::wstring path;
};

bool parseUrl(const std::wstring& url, ParsedUrl& out)
{
	URL_COMPONENTSW uc{};
	uc.dwStructSize = sizeof(uc);
	wchar_t hostBuf[256] = {};
	wchar_t pathBuf[2048] = {};
	uc.lpszHostName = hostBuf;
	uc.dwHostNameLength = 256;
	uc.lpszUrlPath = pathBuf;
	uc.dwUrlPathLength = 2048;

	if (!WinHttpCrackUrl(url.c_str(), static_cast<DWORD>(url.size()), 0, &uc)) {
		return false;
	}
	out.https = (uc.nScheme == INTERNET_SCHEME_HTTPS);
	out.host.assign(uc.lpszHostName, uc.dwHostNameLength);
	out.port = uc.nPort;
	out.path.assign(uc.lpszUrlPath, uc.dwUrlPathLength);
	if (out.path.empty()) {
		out.path = L"/";
	}
	return true;
}

bool httpGetToString(const std::wstring& url, std::string& outBody, std::wstring& outErr)
{
	ParsedUrl parsed;
	if (!parseUrl(url, parsed)) {
		outErr = L"Invalid URL: " + url;
		return false;
	}

	HINTERNET hSession = WinHttpOpen(
		L"VentusInstaller/1.0", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0
	);
	if (!hSession) {
		outErr = L"WinHttpOpen failed";
		return false;
	}
	HINTERNET hConnect = WinHttpConnect(hSession, parsed.host.c_str(), parsed.port, 0);
	if (!hConnect) {
		WinHttpCloseHandle(hSession);
		outErr = L"Failed to connect to " + parsed.host;
		return false;
	}
	DWORD flags = parsed.https ? WINHTTP_FLAG_SECURE : 0;
	HINTERNET hReq = WinHttpOpenRequest(
		hConnect, L"GET", parsed.path.c_str(), nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, flags
	);
	if (!hReq) {
		WinHttpCloseHandle(hConnect);
		WinHttpCloseHandle(hSession);
		outErr = L"WinHttpOpenRequest failed";
		return false;
	}

	bool ok = false;
	if (WinHttpSendRequest(hReq, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
		WinHttpReceiveResponse(hReq, nullptr)) {
		DWORD statusCode = 0;
		DWORD sz = sizeof(statusCode);
		WinHttpQueryHeaders(
			hReq,
			WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
			WINHTTP_HEADER_NAME_BY_INDEX,
			&statusCode,
			&sz,
			WINHTTP_NO_HEADER_INDEX
		);
		if (statusCode == 200) {
			outBody.clear();
			DWORD avail = 0;
			while (WinHttpQueryDataAvailable(hReq, &avail) && avail > 0) {
				std::string chunk(avail, '\0');
				DWORD read = 0;
				if (WinHttpReadData(hReq, chunk.data(), avail, &read) && read > 0) {
					outBody.append(chunk.data(), read);
				}
			}
			ok = true;
		}
		else {
			outErr = L"HTTP " + std::to_wstring(statusCode) + L" from " + url;
		}
	}
	else {
		outErr = L"Network error fetching " + url;
	}

	WinHttpCloseHandle(hReq);
	WinHttpCloseHandle(hConnect);
	WinHttpCloseHandle(hSession);
	return ok;
}

bool httpDownloadToFile(const std::wstring& url, const fs::path& dstPath, std::wstring& outErr)
{
	ParsedUrl parsed;
	if (!parseUrl(url, parsed)) {
		outErr = L"Invalid download URL";
		return false;
	}

	HINTERNET hSession = WinHttpOpen(
		L"VentusInstaller/1.0", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0
	);
	if (!hSession) {
		outErr = L"WinHttpOpen failed";
		return false;
	}
	HINTERNET hConnect = WinHttpConnect(hSession, parsed.host.c_str(), parsed.port, 0);
	if (!hConnect) {
		WinHttpCloseHandle(hSession);
		outErr = L"Failed to connect to " + parsed.host;
		return false;
	}
	DWORD flags = parsed.https ? WINHTTP_FLAG_SECURE : 0;
	HINTERNET hReq = WinHttpOpenRequest(
		hConnect, L"GET", parsed.path.c_str(), nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, flags
	);
	if (!hReq) {
		WinHttpCloseHandle(hConnect);
		WinHttpCloseHandle(hSession);
		outErr = L"WinHttpOpenRequest failed";
		return false;
	}

	bool ok = false;
	if (WinHttpSendRequest(hReq, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
		WinHttpReceiveResponse(hReq, nullptr)) {
		DWORD statusCode = 0;
		DWORD sz = sizeof(statusCode);
		WinHttpQueryHeaders(
			hReq,
			WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
			WINHTTP_HEADER_NAME_BY_INDEX,
			&statusCode,
			&sz,
			WINHTTP_NO_HEADER_INDEX
		);
		if (statusCode == 200) {
			wchar_t lenBuf[64] = {};
			DWORD lenBufSz = sizeof(lenBuf);
			uint64_t totalBytes = 0;
			if (WinHttpQueryHeaders(
					hReq, WINHTTP_QUERY_CONTENT_LENGTH, WINHTTP_HEADER_NAME_BY_INDEX, lenBuf, &lenBufSz, WINHTTP_NO_HEADER_INDEX
				)) {
				totalBytes = _wcstoui64(lenBuf, nullptr, 10);
			}

			std::ofstream out(dstPath, std::ios::binary | std::ios::trunc);
			if (!out) {
				outErr = L"Cannot write temporary download file";
			}
			else {
				uint64_t downloaded = 0;
				std::vector<char> buf(65536);
				DWORD avail = 0;
				while (WinHttpQueryDataAvailable(hReq, &avail) && avail > 0) {
					DWORD toRead = std::min<DWORD>(avail, static_cast<DWORD>(buf.size()));
					DWORD read = 0;
					if (WinHttpReadData(hReq, buf.data(), toRead, &read) && read > 0) {
						out.write(buf.data(), read);
						downloaded += read;
						if (totalBytes > 0) {
							int pct = static_cast<int>((downloaded * 60) / totalBytes) + 10; // 10..70%
							setProgress(pct);
						}
					}
				}
				out.close();
				ok = out.good();
				if (!ok) {
					outErr = L"Failed writing downloaded package";
				}
			}
		}
		else {
			outErr = L"Download failed (HTTP " + std::to_wstring(statusCode) + L")";
		}
	}
	else {
		outErr = L"Network error downloading package";
	}

	WinHttpCloseHandle(hReq);
	WinHttpCloseHandle(hConnect);
	WinHttpCloseHandle(hSession);
	return ok;
}

std::wstring tarExePath()
{
	wchar_t sysDir[MAX_PATH] = {};
	UINT len = GetSystemDirectoryW(sysDir, MAX_PATH);
	if (len > 0 && len < MAX_PATH) {
		fs::path p = fs::path(std::wstring(sysDir, len)) / L"tar.exe";
		std::error_code ec;
		if (fs::is_regular_file(p, ec)) {
			return L"\"" + p.wstring() + L"\"";
		}
	}
	return L"tar.exe";
}

void writeAppSettingsFile(const fs::path& installDir)
{
	std::ofstream cfg(installDir / L"AppSettings.xml", std::ios::binary | std::ios::trunc);
	cfg << "<Settings>\r\n"
		<< "\t<BaseUrl>" << wideToUtf8(kDefaultBaseUrl) << "</BaseUrl>\r\n"
		<< "\t<ContentFolder>content</ContentFolder>\r\n"
		<< "\t<SilentCrashReport>false</SilentCrashReport>\r\n"
		<< "</Settings>\r\n";
}

bool copyContentTree(const fs::path& srcRoot, const fs::path& dstRoot, int& copiedFiles, int& failedFiles)
{
	copiedFiles = 0;
	failedFiles = 0;
	std::error_code ec;
	fs::create_directories(dstRoot, ec);
	for (fs::recursive_directory_iterator it(srcRoot, fs::directory_options::skip_permission_denied, ec), end;
		 it != end;
		 it.increment(ec)) {
		if (ec) {
			continue;
		}
		const fs::path rel = fs::relative(it->path(), srcRoot, ec);
		if (ec || rel.empty()) {
			continue;
		}
		const fs::path target = dstRoot / rel;
		if (it->is_directory(ec)) {
			fs::create_directories(target, ec);
			continue;
		}
		if (it->is_regular_file(ec)) {
			fs::create_directories(target.parent_path(), ec);
			DWORD attrs = GetFileAttributesW(target.c_str());
			if (attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_READONLY)) {
				SetFileAttributesW(target.c_str(), attrs & ~FILE_ATTRIBUTE_READONLY);
			}
			if (CopyFileW(it->path().c_str(), target.c_str(), FALSE)) {
				DWORD newAttrs = GetFileAttributesW(target.c_str());
				if (newAttrs != INVALID_FILE_ATTRIBUTES && (newAttrs & FILE_ATTRIBUTE_READONLY)) {
					SetFileAttributesW(target.c_str(), newAttrs & ~FILE_ATTRIBUTE_READONLY);
				}
				++copiedFiles;
			}
			else {
				++failedFiles;
			}
		}
	}
	return failedFiles == 0 && isValidContentDir(dstRoot);
}

bool runHiddenProcess(const std::wstring& cmdLine, DWORD& exitCode)
{
	STARTUPINFOW si{};
	si.cb = sizeof(si);
	si.dwFlags = STARTF_USESHOWWINDOW;
	si.wShowWindow = SW_HIDE;
	PROCESS_INFORMATION pi{};

	std::wstring mutableCmd = cmdLine;
	if (!CreateProcessW(nullptr, mutableCmd.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
		return false;
	}
	WaitForSingleObject(pi.hProcess, INFINITE);
	GetExitCodeProcess(pi.hProcess, &exitCode);
	CloseHandle(pi.hThread);
	CloseHandle(pi.hProcess);
	return true;
}

bool setRegistryString(HKEY root, const wchar_t* subKey, const wchar_t* valueName, const std::wstring& value)
{
	HKEY key = nullptr;
	if (RegCreateKeyExW(root, subKey, 0, nullptr, 0, KEY_WRITE, nullptr, &key, nullptr) != ERROR_SUCCESS) {
		return false;
	}
	DWORD bytes = static_cast<DWORD>((value.size() + 1) * sizeof(wchar_t));
	LONG status = RegSetValueExW(key, valueName, 0, REG_SZ, reinterpret_cast<const BYTE*>(value.c_str()), bytes);
	RegCloseKey(key);
	return status == ERROR_SUCCESS;
}

bool setRegistryDword(HKEY root, const wchar_t* subKey, const wchar_t* valueName, DWORD value)
{
	HKEY key = nullptr;
	if (RegCreateKeyExW(root, subKey, 0, nullptr, 0, KEY_WRITE, nullptr, &key, nullptr) != ERROR_SUCCESS) {
		return false;
	}
	LONG status = RegSetValueExW(key, valueName, 0, REG_DWORD, reinterpret_cast<const BYTE*>(&value), sizeof(DWORD));
	RegCloseKey(key);
	return status == ERROR_SUCCESS;
}

bool registerProtocolAndSettings(const fs::path& playerExe, const std::wstring& baseUrl)
{
	const std::wstring exe = playerExe.wstring();
	const std::wstring icon = exe + L",0";
	const std::wstring cmd = L"\"" + exe + L"\" \"%1\"";

	bool ok = true;
	for (const wchar_t* scheme : {L"ventus-player", L"openrbx-player"}) {
		std::wstring rootKey = std::wstring(L"Software\\Classes\\") + scheme;
		ok = setRegistryString(HKEY_CURRENT_USER, rootKey.c_str(), nullptr, L"URL:Ventus Protocol") && ok;
		ok = setRegistryString(HKEY_CURRENT_USER, rootKey.c_str(), L"URL Protocol", L"") && ok;
		ok = setRegistryString(HKEY_CURRENT_USER, (rootKey + L"\\DefaultIcon").c_str(), nullptr, icon) && ok;
		ok = setRegistryString(HKEY_CURRENT_USER, (rootKey + L"\\shell\\open\\command").c_str(), nullptr, cmd) && ok;
	}

	ok = setRegistryDword(HKEY_CURRENT_USER, L"Software\\Ventus", L"SkipTrustCheck", 1) && ok;
	ok = setRegistryString(HKEY_CURRENT_USER, L"Software\\Ventus", L"BaseUrl", baseUrl) && ok;
	ok = setRegistryDword(HKEY_CURRENT_USER, L"Software\\OpenRBX", L"SkipTrustCheck", 1) && ok;
	ok = setRegistryString(HKEY_CURRENT_USER, L"Software\\OpenRBX", L"BaseUrl", baseUrl) && ok;

	SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
	return ok;
}

bool createShortcut(const fs::path& lnkPath, const fs::path& targetExe, const std::wstring& description)
{
	IShellLinkW* psl = nullptr;
	if (FAILED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_IShellLinkW, reinterpret_cast<void**>(&psl)))) {
		return false;
	}
	psl->SetPath(targetExe.c_str());
	psl->SetWorkingDirectory(targetExe.parent_path().c_str());
	psl->SetDescription(description.c_str());
	psl->SetIconLocation(targetExe.c_str(), 0);

	IPersistFile* ppf = nullptr;
	bool ok = false;
	if (SUCCEEDED(psl->QueryInterface(IID_IPersistFile, reinterpret_cast<void**>(&ppf)))) {
		std::error_code ec;
		fs::create_directories(lnkPath.parent_path(), ec);
		ok = SUCCEEDED(ppf->Save(lnkPath.c_str(), TRUE));
		ppf->Release();
	}
	psl->Release();
	return ok;
}

void createAllShortcuts(const fs::path& installDir)
{
	const fs::path playerExe = installDir / L"Ventus.exe";
	const fs::path studioExe = installDir / L"VentusStudio.exe";
	const fs::path managerExe = installDir / L"VentusManager.exe";

	wchar_t* desktop = nullptr;
	if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Desktop, 0, nullptr, &desktop)) && desktop) {
		fs::path d(desktop);
		createShortcut(d / L"Ventus.lnk", playerExe, L"Ventus Player");
		createShortcut(d / L"Ventus Studio.lnk", studioExe, L"Ventus Studio");
		createShortcut(d / L"Ventus Manager.lnk", managerExe, L"Ventus Manager");
		CoTaskMemFree(desktop);
	}

	wchar_t* programs = nullptr;
	if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Programs, 0, nullptr, &programs)) && programs) {
		fs::path p = fs::path(programs) / L"Ventus";
		createShortcut(p / L"Ventus.lnk", playerExe, L"Ventus Player");
		createShortcut(p / L"Ventus Studio.lnk", studioExe, L"Ventus Studio");
		createShortcut(p / L"Ventus Manager.lnk", managerExe, L"Install, verify, and update Ventus");
		CoTaskMemFree(programs);
	}
}

std::string readInstalledVersion(const fs::path& installDir)
{
	std::ifstream f(installDir / L"version.json");
	if (!f) {
		return {};
	}
	try {
		json j = json::parse(f);
		return j.value("version", "");
	}
	catch (...) {
		return {};
	}
}

bool fetchManifest(json& outManifest, std::wstring& outErr)
{
	std::string body;
	std::wstring url = std::wstring(kDefaultBaseUrl) + kManifestPath;
	if (!httpGetToString(url, body, outErr)) {
		return false;
	}
	try {
		outManifest = json::parse(body);
		return true;
	}
	catch (const std::exception& e) {
		outErr = L"Invalid manifest JSON: " + utf8ToWide(e.what());
		return false;
	}
}

void runCheckVersionWorker()
{
	setStatusText(L"Checking latest Ventus version...");
	const fs::path installDir = getInstallDir();
	const std::string localVer = readInstalledVersion(installDir);

	json manifest;
	std::wstring err;
	if (!fetchManifest(manifest, err)) {
		setVersionText(L"Installed: " + (localVer.empty() ? L"Not installed" : utf8ToWide(localVer)) + L"  |  Server: Offline");
		setStatusText(L"Could not reach update server.");
		logLine(L"[WARN] " + err);
		PostMessageW(g_app.hwnd, WM_APP_DONE, 0, 0);
		return;
	}

	const std::string remoteVer = manifest.value("version", "unknown");
	std::wstring verLine = L"Installed: " + (localVer.empty() ? L"Not installed" : utf8ToWide(localVer)) +
						   L"   |   Latest: " + utf8ToWide(remoteVer);
	setVersionText(verLine);

	if (localVer.empty()) {
		setStatusText(L"Ready to install Ventus " + utf8ToWide(remoteVer) + L". Select your content folder and click Install.");
		logLine(L"[INFO] Latest release on server: " + utf8ToWide(remoteVer));
	}
	else if (localVer == remoteVer) {
		setStatusText(L"Ventus is up to date (" + utf8ToWide(remoteVer) + L").");
		logLine(L"[OK] Installed version matches latest release: " + utf8ToWide(remoteVer));
	}
	else {
		setStatusText(L"Update available: " + utf8ToWide(localVer) + L" -> " + utf8ToWide(remoteVer));
		logLine(L"[UPDATE] New version available: " + utf8ToWide(remoteVer));
	}

	PostMessageW(g_app.hwnd, WM_APP_DONE, 0, 0);
}

void runVerifyWorker()
{
	CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
	setProgress(5);
	setStatusText(L"Verifying installed files against server manifest...");
	logLine(L"--- Integrity & Update Verification ---");

	const fs::path installDir = getInstallDir();
	json manifest;
	std::wstring err;
	if (!fetchManifest(manifest, err)) {
		logLine(L"[ERROR] " + err);
		setStatusText(L"Verification failed: could not fetch manifest.");
		setProgress(0);
		CoUninitialize();
		PostMessageW(g_app.hwnd, WM_APP_DONE, 0, 0);
		return;
	}

	const std::string remoteVer = manifest.value("version", "");
	const std::string localVer = readInstalledVersion(installDir);
	logLine(L"Server version: " + utf8ToWide(remoteVer) + L" | Installed: " + (localVer.empty() ? L"(none)" : utf8ToWide(localVer)));

	int okCount = 0;
	int failCount = 0;
	if (manifest.contains("files") && manifest["files"].is_object()) {
		const auto& files = manifest["files"];
		const int total = std::max(1, static_cast<int>(files.size()));
		int idx = 0;
		for (auto it = files.begin(); it != files.end(); ++it) {
			++idx;
			setProgress(10 + (idx * 75) / total);
			std::wstring relPath = utf8ToWide(it.key());
			std::string expectedHash = it.value().get<std::string>();
			fs::path fullPath = installDir / relPath;
			if (!fs::exists(fullPath)) {
				logLine(L"[MISSING] " + relPath);
				++failCount;
				continue;
			}
			std::string actualHash = sha256File(fullPath);
			if (_stricmp(actualHash.c_str(), expectedHash.c_str()) == 0) {
				++okCount;
			}
			else {
				logLine(L"[MISMATCH] " + relPath + L" (outdated or modified)");
				++failCount;
			}
		}
	}

	bool contentOk = isValidContentDir(installDir / L"content");
	logLine(contentOk ? L"[OK] content/ folder verified." : L"[MISSING] content/ folder (fonts/character.rbxm or textures/surfaces.png).");

	setProgress(100);
	if (failCount == 0 && contentOk) {
		setStatusText(L"All " + std::to_wstring(okCount) + L" files verified OK! Ventus is up to date.");
		logLine(L"[PASS] Integrity verified: " + std::to_wstring(okCount) + L" files matched SHA-256.");
	}
	else {
		setStatusText(L"Verification found " + std::to_wstring(failCount) + L" file issue(s). Click Install / Update to repair.");
		logLine(L"[WARN] " + std::to_wstring(okCount) + L" OK, " + std::to_wstring(failCount) + L" missing/mismatched.");
	}

	CoUninitialize();
	PostMessageW(g_app.hwnd, WM_APP_DONE, 0, 0);
}

void runInstallWorker(fs::path userContentInput)
{
	CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
	setProgress(2);
	setStatusText(L"Fetching latest Ventus release manifest...");
	logLine(L"--- Starting Ventus Setup / Update ---");

	const fs::path installDir = getInstallDir();
	const fs::path destContent = installDir / L"content";
	fs::path resolvedContent = resolveContentDir(userContentInput);
	if (resolvedContent.empty() && isValidContentDir(destContent)) {
		resolvedContent = destContent;
	}
	if (resolvedContent.empty()) {
		logLine(L"[ERROR] Valid 'content' folder not selected (must contain fonts\\character.rbxm or textures\\surfaces.png).");
		setStatusText(L"Please select your 2007 content folder first.");
		setProgress(0);
		CoUninitialize();
		PostMessageW(g_app.hwnd, WM_APP_DONE, 0, 0);
		return;
	}

	json manifest;
	std::wstring err;
	if (!fetchManifest(manifest, err)) {
		logLine(L"[ERROR] " + err);
		setStatusText(L"Failed to fetch manifest from server.");
		setProgress(0);
		CoUninitialize();
		PostMessageW(g_app.hwnd, WM_APP_DONE, 0, 0);
		return;
	}

	const std::string version = manifest.value("version", "0.3.676");
	const std::string expectedZipSha = manifest.value("sha256", "");
	std::wstring downloadUrl = utf8ToWide(manifest.value("download_url", ""));
	if (downloadUrl.empty()) {
		downloadUrl = std::wstring(kDefaultBaseUrl) + L"/downloads/ventus-client.zip";
	}
	else if (downloadUrl.starts_with(L"/")) {
		downloadUrl = std::wstring(kDefaultBaseUrl) + downloadUrl;
	}

	logLine(L"[INFO] Target version: " + utf8ToWide(version));
	logLine(L"[INFO] Install folder: " + installDir.wstring());

	std::error_code ec;
	fs::create_directories(installDir, ec);

	// Download client package
	setStatusText(L"Downloading Ventus " + utf8ToWide(version) + L"...");
	setProgress(10);
	const fs::path tempZip = fs::temp_directory_path(ec) / L"ventus-client-download.zip";
	if (!httpDownloadToFile(downloadUrl, tempZip, err)) {
		logLine(L"[ERROR] " + err);
		setStatusText(L"Download failed.");
		setProgress(0);
		CoUninitialize();
		PostMessageW(g_app.hwnd, WM_APP_DONE, 0, 0);
		return;
	}

	// Verify package SHA-256
	setStatusText(L"Verifying package SHA-256...");
	setProgress(72);
	const std::string actualZipSha = sha256File(tempZip);
	if (!expectedZipSha.empty() && _stricmp(actualZipSha.c_str(), expectedZipSha.c_str()) != 0) {
		fs::remove(tempZip, ec);
		logLine(L"[ERROR] SHA-256 mismatch! Expected: " + utf8ToWide(expectedZipSha) + L", Got: " + utf8ToWide(actualZipSha));
		setStatusText(L"Download integrity check failed!");
		setProgress(0);
		CoUninitialize();
		PostMessageW(g_app.hwnd, WM_APP_DONE, 0, 0);
		return;
	}
	logLine(L"[OK] Package SHA-256 verified: " + utf8ToWide(actualZipSha.substr(0, 16)) + L"...");

	// Extract with built-in Windows tar.exe (preserves existing content/ folder)
	setStatusText(L"Extracting Ventus binaries...");
	setProgress(78);
	DWORD tarExit = 1;
	std::wstring tarCmd = tarExePath() + L" -xf \"" + tempZip.wstring() + L"\" -C \"" + installDir.wstring() + L"\"";
	if (!runHiddenProcess(tarCmd, tarExit) || tarExit != 0) {
		fs::remove(tempZip, ec);
		logLine(L"[ERROR] Extraction failed (close Ventus / Ventus Studio if running and retry).");
		setStatusText(L"Extraction failed. Make sure Ventus is closed.");
		setProgress(0);
		CoUninitialize();
		PostMessageW(g_app.hwnd, WM_APP_DONE, 0, 0);
		return;
	}
	fs::remove(tempZip, ec);
	logLine(L"[OK] Extracted client binaries.");

	// Copy content folder if source != destination
	setStatusText(L"Setting up content folder...");
	setProgress(86);
	fs::path canonSrc = fs::weakly_canonical(resolvedContent, ec);
	fs::path canonDst = fs::weakly_canonical(destContent, ec);
	if (canonSrc != canonDst) {
		logLine(L"[INFO] Copying content from " + resolvedContent.wstring() + L" ...");
		int copiedFiles = 0;
		int failedFiles = 0;
		if (copyContentTree(resolvedContent, destContent, copiedFiles, failedFiles)) {
			logLine(L"[OK] Content folder installed (" + std::to_wstring(copiedFiles) + L" files).");
		}
		else {
			logLine(L"[WARN] Copied " + std::to_wstring(copiedFiles) + L" content files (" +
					std::to_wstring(failedFiles) + L" skipped).");
		}
	}
	else {
		logLine(L"[OK] Existing content folder preserved.");
	}

	// Write AppSettings.xml
	setStatusText(L"Configuring AppSettings.xml & protocol handler...");
	setProgress(92);
	writeAppSettingsFile(installDir);

	// Copy self as VentusManager.exe
	const fs::path selfExe = getSelfExePath();
	const fs::path managerExe = installDir / L"VentusManager.exe";
	if (fs::weakly_canonical(selfExe, ec) != fs::weakly_canonical(managerExe, ec)) {
		fs::copy_file(selfExe, managerExe, fs::copy_options::overwrite_existing, ec);
		if (ec) {
			logLine(L"[WARN] Could not update VentusManager.exe copy: " + utf8ToWide(ec.message()));
		}
	}

	// Register protocol handler -> VentusManager.exe so every game launch checks for updates first
	registerProtocolAndSettings(managerExe, kDefaultBaseUrl);
	createAllShortcuts(installDir);
	logLine(L"[OK] Registered ventus-player: -> VentusManager.exe & shortcuts.");

	// Verify critical runtime pieces before finishing
	const bool playerOk = fs::is_regular_file(installDir / L"Ventus.exe", ec);
	const bool studioOk = fs::is_regular_file(installDir / L"VentusStudio.exe", ec);
	const bool contentOk = isValidContentDir(destContent);
	const bool settingsOk = fs::is_regular_file(installDir / L"AppSettings.xml", ec);
	if (!playerOk || !studioOk || !contentOk || !settingsOk) {
		logLine(L"[ERROR] Installation incomplete — check write permissions in " + installDir.wstring());
		setStatusText(L"Installation incomplete. Check log details.");
		setProgress(0);
		CoUninitialize();
		PostMessageW(g_app.hwnd, WM_APP_DONE, 0, 0);
		return;
	}

	// Save version.json
	{
		json localMeta = {
			{"version", version},
			{"sha256", actualZipSha},
			{"base_url", wideToUtf8(kDefaultBaseUrl)},
		};
		std::ofstream vf(installDir / L"version.json", std::ios::binary | std::ios::trunc);
		vf << localMeta.dump(2) << "\n";
	}

	setVersionText(L"Installed: " + utf8ToWide(version) + L"   |   Latest: " + utf8ToWide(version));
	setProgress(100);
	setStatusText(L"Ventus is installed and ready to play!");
	logLine(L"[DONE] Ventus " + utf8ToWide(version) + L" is ready! Click Play on any game to launch.");

	CoUninitialize();
	PostMessageW(g_app.hwnd, WM_APP_DONE, 1, 0);
}

bool launchVentusClient(const fs::path& installDir, const std::wstring& uri)
{
	const fs::path playerExe = installDir / L"Ventus.exe";
	if (!fs::is_regular_file(playerExe)) {
		return false;
	}
	std::wstring cmdLine = L"\"" + playerExe.wstring() + L"\"";
	if (!uri.empty()) {
		cmdLine += L" \"" + uri + L"\"";
	}
	std::vector<wchar_t> cmdBuf(cmdLine.begin(), cmdLine.end());
	cmdBuf.push_back(L'\0');

	STARTUPINFOW si{};
	si.cb = sizeof(si);
	PROCESS_INFORMATION pi{};
	BOOL ok = CreateProcessW(
		playerExe.c_str(),
		cmdBuf.data(),
		nullptr,
		nullptr,
		FALSE,
		0,
		nullptr,
		installDir.c_str(),
		&si,
		&pi
	);
	if (ok) {
		CloseHandle(pi.hThread);
		CloseHandle(pi.hProcess);
		return true;
	}
	return false;
}

void runBootstrapLaunchWorker(const std::wstring& launchUri)
{
	CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
	const fs::path installDir = getInstallDir();
	const fs::path playerExe = installDir / L"Ventus.exe";
	std::error_code ec;

	setStatusText(L"Checking for Ventus updates...");
	setProgress(15);

	json manifest;
	std::wstring err;
	bool needUpdate = !fs::is_regular_file(playerExe);
	if (fetchManifest(manifest, err)) {
		const std::string latestVer = manifest.value("version", "");
		const std::string localVer = readInstalledVersion(installDir);
		if (!latestVer.empty() && localVer != latestVer) {
			needUpdate = true;
		}
		if (needUpdate) {
			const std::string dlRel = manifest.value("download_url", "/downloads/ventus-client.zip");
			std::wstring dlUrl = (dlRel.rfind("http", 0) == 0)
				? utf8ToWide(dlRel)
				: (std::wstring(kDefaultBaseUrl) + utf8ToWide(dlRel));
			const std::string expectedSha = manifest.value("sha256", "");
			fs::create_directories(installDir, ec);
			const fs::path zipPath = fs::temp_directory_path(ec) / L"ventus-client-update.zip";
			setStatusText(L"Updating Ventus to " + utf8ToWide(latestVer) + L"...");
			setProgress(35);
			std::wstring dlErr;
			if (httpDownloadToFile(dlUrl, zipPath, dlErr)) {
				const std::string actualSha = sha256File(zipPath);
				if (expectedSha.empty() || _stricmp(actualSha.c_str(), expectedSha.c_str()) == 0) {
					setStatusText(L"Installing update...");
					setProgress(75);
					DWORD tarExit = 1;
					std::wstring tarCmd = tarExePath() + L" -xf \"" + zipPath.wstring() + L"\" -C \"" + installDir.wstring() + L"\"";
					if (runHiddenProcess(tarCmd, tarExit) && tarExit == 0) {
						std::ofstream vf(installDir / L"version.json", std::ios::binary | std::ios::trunc);
						json localMeta = {
							{"version", latestVer},
							{"sha256", actualSha},
							{"base_url", wideToUtf8(kDefaultBaseUrl)},
						};
						vf << localMeta.dump(2) << "\n";
					}
				}
				fs::remove(zipPath, ec);
			}
		}
	}

	if (fs::is_regular_file(playerExe, ec) && !fs::is_regular_file(installDir / L"AppSettings.xml", ec)) {
		writeAppSettingsFile(installDir);
	}
	if (fs::is_regular_file(playerExe, ec) && !isValidContentDir(installDir / L"content")) {
		MessageBoxW(
			g_app.hwnd,
			L"The 2007 'content' folder is missing. Please open Ventus Manager, select your content folder, and click Install / Update.",
			L"Ventus Manager",
			MB_OK | MB_ICONWARNING
		);
		setProgress(100);
		CoUninitialize();
		PostMessageW(g_app.hwnd, WM_APP_CLOSE, 0, 0);
		return;
	}

	setProgress(95);
	setStatusText(L"Launching Ventus...");
	if (!launchVentusClient(installDir, launchUri)) {
		MessageBoxW(
			g_app.hwnd,
			L"Ventus is not installed yet. Please run Ventus Manager to install Ventus first.",
			L"Ventus Manager",
			MB_OK | MB_ICONWARNING
		);
	}
	setProgress(100);
	CoUninitialize();
	PostMessageW(g_app.hwnd, WM_APP_CLOSE, 0, 0);
}

std::wstring browseForFolder(HWND owner)
{
	IFileOpenDialog* dialog = nullptr;
	std::wstring chosen;
	if (SUCCEEDED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_IFileOpenDialog, reinterpret_cast<void**>(&dialog)))) {
		DWORD options = 0;
		dialog->GetOptions(&options);
		dialog->SetOptions(options | FOS_PICKFOLDERS | FOS_PATHMUSTEXIST);
		dialog->SetTitle(L"Select your 2007 Ventus 'content' folder");
		if (SUCCEEDED(dialog->Show(owner))) {
			IShellItem* item = nullptr;
			if (SUCCEEDED(dialog->GetResult(&item))) {
				PWSTR path = nullptr;
				if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path)) && path) {
					chosen = path;
					CoTaskMemFree(path);
				}
				item->Release();
			}
		}
		dialog->Release();
	}
	return chosen;
}

void setButtonsEnabled(bool enabled)
{
	if (g_app.btnBrowse) EnableWindow(g_app.btnBrowse, enabled ? TRUE : FALSE);
	if (g_app.btnInstall) EnableWindow(g_app.btnInstall, enabled ? TRUE : FALSE);
	if (g_app.btnVerify) EnableWindow(g_app.btnVerify, enabled ? TRUE : FALSE);
	if (g_app.btnCheckUpdate) EnableWindow(g_app.btnCheckUpdate, enabled ? TRUE : FALSE);
}

void startWorker(std::function<void()> fn)
{
	if (g_app.busy.exchange(true)) {
		return;
	}
	if (g_app.worker.joinable()) {
		g_app.worker.join();
	}
	setButtonsEnabled(false);
	g_app.worker = std::thread(std::move(fn));
}

LRESULT CALLBACK wndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
	switch (msg) {
	case WM_CREATE: {
		g_app.hwnd = hwnd;
		g_app.fontNormal = CreateFontW(-14, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
		g_app.fontBold = CreateFontW(-14, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
		g_app.fontTitle = CreateFontW(-20, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");

		if (!g_app.launchUri.empty()) {
			HWND lblTitle = CreateWindowW(L"STATIC", L"Ventus Manager", WS_CHILD | WS_VISIBLE, 18, 14, 400, 28, hwnd, nullptr, nullptr, nullptr);
			SendMessageW(lblTitle, WM_SETFONT, reinterpret_cast<WPARAM>(g_app.fontTitle), TRUE);

			g_app.lblStatus = CreateWindowW(L"STATIC", L"Checking for updates...", WS_CHILD | WS_VISIBLE, 18, 48, 400, 20, hwnd, reinterpret_cast<HMENU>(IDC_LBL_STATUS), nullptr, nullptr);
			SendMessageW(g_app.lblStatus, WM_SETFONT, reinterpret_cast<WPARAM>(g_app.fontNormal), TRUE);

			g_app.progress = CreateWindowExW(0, PROGRESS_CLASSW, nullptr, WS_CHILD | WS_VISIBLE | PBS_SMOOTH, 18, 76, 400, 20, hwnd, reinterpret_cast<HMENU>(IDC_PROGRESS), nullptr, nullptr);
			SendMessageW(g_app.progress, PBM_SETRANGE, 0, MAKELPARAM(0, 100));

			std::wstring uri = g_app.launchUri;
			startWorker([uri]() { runBootstrapLaunchWorker(uri); });
			return 0;
		}

		HWND lblTitle = CreateWindowW(L"STATIC", L"Ventus Manager", WS_CHILD | WS_VISIBLE, 18, 14, 540, 28, hwnd, nullptr, nullptr, nullptr);
		SendMessageW(lblTitle, WM_SETFONT, reinterpret_cast<WPARAM>(g_app.fontTitle), TRUE);

		g_app.lblVersion = CreateWindowW(L"STATIC", L"Checking version...", WS_CHILD | WS_VISIBLE, 18, 46, 540, 20, hwnd, reinterpret_cast<HMENU>(IDC_LBL_VERSION), nullptr, nullptr);
		SendMessageW(g_app.lblVersion, WM_SETFONT, reinterpret_cast<WPARAM>(g_app.fontBold), TRUE);

		HWND lblContent = CreateWindowW(L"STATIC", L"2007 'content' Folder (textures / fonts / sounds):", WS_CHILD | WS_VISIBLE, 18, 78, 420, 20, hwnd, nullptr, nullptr, nullptr);
		SendMessageW(lblContent, WM_SETFONT, reinterpret_cast<WPARAM>(g_app.fontNormal), TRUE);

		g_app.editContent = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"", WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL, 18, 100, 444, 26, hwnd, reinterpret_cast<HMENU>(IDC_EDIT_CONTENT), nullptr, nullptr);
		SendMessageW(g_app.editContent, WM_SETFONT, reinterpret_cast<WPARAM>(g_app.fontNormal), TRUE);

		g_app.btnBrowse = CreateWindowW(L"BUTTON", L"Browse...", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, 470, 100, 90, 26, hwnd, reinterpret_cast<HMENU>(IDC_BTN_BROWSE), nullptr, nullptr);
		SendMessageW(g_app.btnBrowse, WM_SETFONT, reinterpret_cast<WPARAM>(g_app.fontNormal), TRUE);

		g_app.btnInstall = CreateWindowW(L"BUTTON", L"Install / Update", WS_CHILD | WS_VISIBLE | BS_DEFPUSHBUTTON, 18, 138, 174, 32, hwnd, reinterpret_cast<HMENU>(IDC_BTN_INSTALL), nullptr, nullptr);
		SendMessageW(g_app.btnInstall, WM_SETFONT, reinterpret_cast<WPARAM>(g_app.fontBold), TRUE);

		g_app.btnVerify = CreateWindowW(L"BUTTON", L"Verify Files", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, 202, 138, 174, 32, hwnd, reinterpret_cast<HMENU>(IDC_BTN_VERIFY), nullptr, nullptr);
		SendMessageW(g_app.btnVerify, WM_SETFONT, reinterpret_cast<WPARAM>(g_app.fontNormal), TRUE);

		g_app.btnCheckUpdate = CreateWindowW(L"BUTTON", L"Check Updates", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, 386, 138, 174, 32, hwnd, reinterpret_cast<HMENU>(IDC_BTN_CHECK_UPDATE), nullptr, nullptr);
		SendMessageW(g_app.btnCheckUpdate, WM_SETFONT, reinterpret_cast<WPARAM>(g_app.fontNormal), TRUE);

		g_app.lblStatus = CreateWindowW(L"STATIC", L"Initializing...", WS_CHILD | WS_VISIBLE, 18, 180, 542, 20, hwnd, reinterpret_cast<HMENU>(IDC_LBL_STATUS), nullptr, nullptr);
		SendMessageW(g_app.lblStatus, WM_SETFONT, reinterpret_cast<WPARAM>(g_app.fontNormal), TRUE);

		g_app.progress = CreateWindowExW(0, PROGRESS_CLASSW, nullptr, WS_CHILD | WS_VISIBLE | PBS_SMOOTH, 18, 204, 542, 20, hwnd, reinterpret_cast<HMENU>(IDC_PROGRESS), nullptr, nullptr);
		SendMessageW(g_app.progress, PBM_SETRANGE, 0, MAKELPARAM(0, 100));

		g_app.logBox = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"", WS_CHILD | WS_VISIBLE | ES_MULTILINE | ES_AUTOVSCROLL | ES_READONLY | WS_VSCROLL, 18, 234, 542, 165, hwnd, reinterpret_cast<HMENU>(IDC_LOG), nullptr, nullptr);
		SendMessageW(g_app.logBox, WM_SETFONT, reinterpret_cast<WPARAM>(g_app.fontNormal), TRUE);

		fs::path detected = detectInitialContentDir();
		if (!detected.empty()) {
			SetWindowTextW(g_app.editContent, detected.c_str());
		}

		startWorker([]() { runCheckVersionWorker(); });
		return 0;
	}
	case WM_COMMAND: {
		const int id = LOWORD(wParam);
		if (id == IDC_BTN_BROWSE) {
			std::wstring folder = browseForFolder(hwnd);
			if (!folder.empty()) {
				fs::path resolved = resolveContentDir(folder);
				SetWindowTextW(g_app.editContent, resolved.empty() ? folder.c_str() : resolved.c_str());
			}
			return 0;
		}
		if (id == IDC_BTN_INSTALL) {
			wchar_t buf[MAX_PATH * 2] = {};
			GetWindowTextW(g_app.editContent, buf, MAX_PATH * 2);
			fs::path contentPath(buf);
			startWorker([contentPath]() { runInstallWorker(contentPath); });
			return 0;
		}
		if (id == IDC_BTN_VERIFY) {
			startWorker([]() { runVerifyWorker(); });
			return 0;
		}
		if (id == IDC_BTN_CHECK_UPDATE) {
			startWorker([]() { runCheckVersionWorker(); });
			return 0;
		}
		break;
	}
	case WM_APP_LOG: {
		auto* s = reinterpret_cast<std::wstring*>(lParam);
		if (g_app.logBox) {
			int len = GetWindowTextLengthW(g_app.logBox);
			SendMessageW(g_app.logBox, EM_SETSEL, len, len);
			std::wstring line = *s + L"\r\n";
			SendMessageW(g_app.logBox, EM_REPLACESEL, FALSE, reinterpret_cast<LPARAM>(line.c_str()));
		}
		delete s;
		return 0;
	}
	case WM_APP_STATUS: {
		auto* s = reinterpret_cast<std::wstring*>(lParam);
		if (g_app.lblStatus) SetWindowTextW(g_app.lblStatus, s->c_str());
		delete s;
		return 0;
	}
	case WM_APP_VERSION: {
		auto* s = reinterpret_cast<std::wstring*>(lParam);
		if (g_app.lblVersion) SetWindowTextW(g_app.lblVersion, s->c_str());
		delete s;
		return 0;
	}
	case WM_APP_PROGRESS: {
		if (g_app.progress) SendMessageW(g_app.progress, PBM_SETPOS, wParam, 0);
		return 0;
	}
	case WM_APP_DONE: {
		g_app.busy = false;
		setButtonsEnabled(true);
		return 0;
	}
	case WM_APP_CLOSE: {
		DestroyWindow(hwnd);
		return 0;
	}
	case WM_DESTROY: {
		if (g_app.worker.joinable()) {
			g_app.worker.join();
		}
		DeleteObject(g_app.fontNormal);
		DeleteObject(g_app.fontBold);
		DeleteObject(g_app.fontTitle);
		PostQuitMessage(0);
		return 0;
	}
	}
	return DefWindowProcW(hwnd, msg, wParam, lParam);
}

bool isProtocolUri(const std::wstring& arg)
{
	std::wstring lower = arg;
	std::transform(lower.begin(), lower.end(), lower.begin(), [](wchar_t c) { return static_cast<wchar_t>(towlower(c)); });
	return lower.rfind(L"ventus-player:", 0) == 0 ||
		lower.rfind(L"openrbx-player:", 0) == 0 ||
		lower.rfind(L"roblox-player:", 0) == 0;
}

} // namespace

int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE, PWSTR, int nCmdShow)
{
	CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
	INITCOMMONCONTROLSEX icc{sizeof(icc), ICC_PROGRESS_CLASS | ICC_STANDARD_CLASSES};
	InitCommonControlsEx(&icc);

	int argc = 0;
	LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
	if (argv) {
		if (argc >= 2 && isProtocolUri(argv[1])) {
			g_app.launchUri = argv[1];
		}
		LocalFree(argv);
	}

	WNDCLASSEXW wc{};
	wc.cbSize = sizeof(wc);
	wc.lpfnWndProc = wndProc;
	wc.hInstance = hInstance;
	wc.hIcon = LoadIconW(hInstance, MAKEINTRESOURCEW(1));
	wc.hIconSm = LoadIconW(hInstance, MAKEINTRESOURCEW(1));
	wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
	wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
	wc.lpszClassName = kAppClass;
	RegisterClassExW(&wc);

	DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
	RECT r = g_app.launchUri.empty() ? RECT{0, 0, 580, 418} : RECT{0, 0, 436, 114};
	AdjustWindowRect(&r, style, FALSE);
	int w = r.right - r.left;
	int h = r.bottom - r.top;
	int x = (GetSystemMetrics(SM_CXSCREEN) - w) / 2;
	int y = (GetSystemMetrics(SM_CYSCREEN) - h) / 2;

	HWND hwnd = CreateWindowExW(
		0, kAppClass, L"Ventus Manager", style, x, y, w, h, nullptr, nullptr, hInstance, nullptr
	);
	ShowWindow(hwnd, nCmdShow);
	UpdateWindow(hwnd);

	MSG msg{};
	while (GetMessageW(&msg, nullptr, 0, 0)) {
		if (!IsDialogMessageW(hwnd, &msg)) {
			TranslateMessage(&msg);
			DispatchMessageW(&msg);
		}
	}

	CoUninitialize();
	return static_cast<int>(msg.wParam);
}
