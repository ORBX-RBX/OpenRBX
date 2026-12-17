#include "Roblox.h"

#include "AppSettings.h"
#include "AuthenticationNegotiator.h"
#include "CommandIds.h"
#include "CommandLineInfo.h"
#include "ErrorUploader.h"
#include "HtmlDialog.h"
#include "LogManager.h"
#include "Profile.h"
#include "RenderSettings.h"
#include "RobloxDoc.h"
#include "RobloxView.h"
#include "UrlProtocol.h"
#include "VersionInfo.h"
#include "WebBrowser.h"
#include "network/API.h"
#include "platform/Video.h"
#include "platform/Window.h"
#include "security/SecurityContext.h"
#include "util/Http.h"
#include "util/Profiling.h"
#include "util/standardout.h"
#include "v8datamodel/DebugSettings.h"
#include "v8datamodel/factoryregistration.h"

#include <G3D/GImage.h>
#include <SDL3/SDL_error.h>
#include <SDL3/SDL_filesystem.h>
#include <SDL3/SDL_hints.h>
#include <SDL3/SDL_main.h>
#include <SDL3/SDL_messagebox.h>
#include <SDL3/SDL_misc.h>
#include <SDL3/SDL_timer.h>
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <exception>
#include <span>
#include <stdexcept>

#ifdef _WIN32
#include <filesystem>
#include <shlobj.h>
#include <windows.h>
#endif

#ifdef __EMSCRIPTEN__
#include "gpu/WebGpu.h"

#include <emscripten.h>
#endif

#ifndef _WIN32
static const unsigned char playerIcon[] = {
#include "PlayerIcon.inc"
};
#endif

static const char* const appTitle = "Ventus";
static const unsigned timerInterval = 200;
static const int webBrowserPumpInterval = 10;
static const unsigned crashReportTemplateId = 124;

static std::string extractUrlOrigin(const std::string& url)
{
	if (!url.starts_with("http://") && !url.starts_with("https://")) {
		return "";
	}
	std::string::size_type schemeEnd = url.find("://");
	if (schemeEnd == std::string::npos) {
		return "";
	}
	std::string::size_type authorityStart = schemeEnd + 3;
	std::string::size_type pathStart = url.find_first_of("/?#", authorityStart);
	if (pathStart == authorityStart) {
		return "";
	}
	return pathStart == std::string::npos ? url : url.substr(0, pathStart);
}

static std::string extractUrlHost(const std::string& url)
{
	std::string::size_type start = url.find("://");
	start = start == std::string::npos ? 0 : start + 3;
	std::string::size_type userInfo = url.find('@', start);
	std::string::size_type end = url.find_first_of("/?#", start);
	if (userInfo != std::string::npos && userInfo < end) {
		start = userInfo + 1;
	}
	return url.substr(start, url.find_first_of(":/?#", start) - start);
}

#ifdef _WIN32
static bool setRegistryString(HKEY root, const wchar_t* subKey, const wchar_t* valueName, const std::wstring& value)
{
	HKEY key = nullptr;
	if (RegCreateKeyExW(root, subKey, 0, nullptr, 0, KEY_WRITE, nullptr, &key, nullptr) != ERROR_SUCCESS) {
		return false;
	}
	const DWORD byteLength = static_cast<DWORD>((value.size() + 1) * sizeof(wchar_t));
	LONG status = RegSetValueExW(
		key, valueName, 0, REG_SZ, reinterpret_cast<const BYTE*>(value.c_str()), byteLength
	);
	RegCloseKey(key);
	return status == ERROR_SUCCESS;
}

static bool registerProtocolHandler()
{
	wchar_t exePath[MAX_PATH] = {};
	DWORD length = GetModuleFileNameW(nullptr, exePath, MAX_PATH);
	if (length == 0 || length >= MAX_PATH) {
		return false;
	}

	const std::wstring exe(exePath, length);
	std::filesystem::path targetExe(exe);
	const std::filesystem::path managerExe = targetExe.parent_path() / L"VentusManager.exe";
	std::error_code ec;
	if (std::filesystem::is_regular_file(managerExe, ec)) {
		targetExe = managerExe;
	}
	const std::wstring icon = exe + L",0";
	const std::wstring command = L"\"" + targetExe.wstring() + L"\" \"%1\"";

	bool ok = setRegistryString(
		HKEY_CURRENT_USER, L"Software\\Classes\\ventus-player", nullptr, L"URL:Ventus Protocol"
	);
	ok = setRegistryString(HKEY_CURRENT_USER, L"Software\\Classes\\ventus-player", L"URL Protocol", L"") && ok;
	ok = setRegistryString(HKEY_CURRENT_USER, L"Software\\Classes\\ventus-player\\DefaultIcon", nullptr, icon) && ok;
	ok = setRegistryString(
			 HKEY_CURRENT_USER, L"Software\\Classes\\ventus-player\\shell\\open\\command", nullptr, command
		 ) &&
		 ok;
	// Also keep legacy openrbx-player: registered pointing to Ventus.exe
	setRegistryString(HKEY_CURRENT_USER, L"Software\\Classes\\openrbx-player", nullptr, L"URL:Ventus Protocol");
	setRegistryString(HKEY_CURRENT_USER, L"Software\\Classes\\openrbx-player", L"URL Protocol", L"");
	setRegistryString(HKEY_CURRENT_USER, L"Software\\Classes\\openrbx-player\\DefaultIcon", nullptr, icon);
	setRegistryString(HKEY_CURRENT_USER, L"Software\\Classes\\openrbx-player\\shell\\open\\command", nullptr, command);

	if (ok) {
		SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
	}
	return ok;
}

static bool unregisterProtocolHandler()
{
	LONG status = RegDeleteTreeW(HKEY_CURRENT_USER, L"Software\\Classes\\ventus-player");
	RegDeleteTreeW(HKEY_CURRENT_USER, L"Software\\Classes\\openrbx-player");
	if (status == ERROR_SUCCESS || status == ERROR_FILE_NOT_FOUND) {
		SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
		return true;
	}
	return false;
}
#endif

#ifndef _WIN32
struct WindowPlacement
{
	int32_t x;
	int32_t y;
	int32_t width;
	int32_t height;
	int32_t maximized;
};
#endif

CRobloxApp::CRobloxApp() = default;

CRobloxApp::~CRobloxApp() = default;

const char* CRobloxApp::appName() const
{
	return appTitle;
}

RBX::Platform::Window& CRobloxApp::mainWindow() const
{
	return *m_view->window()->window();
}

std::shared_ptr<CWorkspace> CRobloxApp::playWorkspace()
{
	mainWindow().raise();
	return m_document->workspace();
}

bool CRobloxApp::isFullScreen() const
{
	return m_view && m_view->window() && m_view->window()->window() && m_view->window()->window()->fullscreen();
}

void CRobloxApp::postCommand(unsigned id)
{
	post([this, id]() { executeCommand(id); });
}

void CRobloxApp::executeCommand(unsigned id)
{
	switch (id) {
	case ID_APP_EXIT:
		m_running = false;
		break;
	case ID_VIEW_FULL_SCREEN:
		setFullScreen(!isFullScreen());
		break;
	case ID_HELP:
		SDL_OpenURL("https://github.com/OpenRBX-org/OpenRBX");
		break;
	case ID_TOOLS_REPORT_ABUSE:
		m_document->reportAbuse();
		break;
	case ID_TOOLS_REPORT_CRASHES:
		reportCrashes();
		break;
	default:
		if (m_view) {
			m_view->executeCommand(id);
		}
		break;
	}
}

void CRobloxApp::reportCrashes()
{
}

void CRobloxApp::addFrame(std::unique_ptr<CHtmlView> frame)
{
	m_frames.push_back(std::move(frame));
}

void CRobloxApp::closeFrame(CHtmlView* frame)
{
	post([this, frame]() {
		std::erase_if(m_frames, [frame](const std::unique_ptr<CHtmlView>& owned) { return owned.get() == frame; });
	});
}

void CRobloxApp::setFullScreen(bool fullScreen)
{
	RBX::Platform::Window& window = mainWindow();
	if (fullScreen == window.fullscreen()) {
		return;
	}

	window.setMaximumSize(0, 0);
	window.setFullscreen(fullScreen, 0, 0);
}

void CRobloxApp::updateMaximumSize()
{
	mainWindow().setMaximumSize(0, 0);
}

void CRobloxApp::post(std::function<void()> function)
{
	{
		std::scoped_lock lock(m_postedMutex);
		m_posted.push_back(std::move(function));
	}
	if (m_video) {
		m_video->wake();
	}
}

void CRobloxApp::post(std::weak_ptr<bool> alive, std::function<void()> function)
{
	post([alive = std::move(alive), function = std::move(function)]() {
		if (!alive.expired()) {
			function();
		}
	});
}

void CRobloxApp::runPosted()
{
	std::vector<std::function<void()>> posted;
	{
		std::scoped_lock lock(m_postedMutex);
		posted.swap(m_posted);
	}
	for (std::function<void()>& function : posted) {
		function();
	}
}

void CRobloxApp::attach(RBX::Platform::Window& window)
{
	window.setTitle(appTitle);
#ifndef _WIN32
	G3D::GImage icon(playerIcon, static_cast<int>(sizeof(playerIcon)), G3D::GImage::PNG);
	if (icon.channels == 4) {
		window.setIcon(
			std::as_bytes(std::span(icon.byte(), static_cast<std::size_t>(icon.width) * icon.height * 4)),
			icon.width,
			icon.height
		);
	}
#endif
	window.setMaximumSize(0, 0);
	restorePlacement(window);
}

void CRobloxApp::restorePlacement(RBX::Platform::Window& window)
{
	bool maximized = false;
	bool restored = false;

	std::vector<uint8_t> placement;
#ifdef _WIN32
	WINDOWPLACEMENT windowPos = {sizeof(windowPos)};
	if (Profile::GetProfileBinary("Settings", "CMainFrameV2", placement) && placement.size() == sizeof(windowPos)) {
		std::memcpy(&windowPos, placement.data(), sizeof(windowPos));
		maximized = windowPos.showCmd == SW_SHOWMAXIMIZED;
		windowPos.showCmd = SW_HIDE;
		restored = SetWindowPlacement(reinterpret_cast<HWND>(window.handle()), &windowPos) != FALSE;
	}
#else
	WindowPlacement windowPos;
	if (Profile::GetProfileBinary("Settings", "CMainFrameV2", placement) && placement.size() == sizeof(windowPos)) {
		std::memcpy(&windowPos, placement.data(), sizeof(windowPos));
		maximized = windowPos.maximized != 0;
		window.setSize(windowPos.width, windowPos.height);
		window.setPosition(windowPos.x, windowPos.y);
		restored = true;
	}
#endif

	if (!restored) {
		G3D::Vector2int16 maximumSize = CRenderSettings::singleton().getFullscreenSize();
		int width = 0;
		int height = 0;
		if (window.usableDisplaySize(width, height)) {
			window.setSize(std::min<int>(width * 3 / 4, maximumSize.x), std::min<int>(height * 3 / 4, maximumSize.y));
		}
		window.center();
	}

	window.show();
	if (maximized) {
		window.maximize();
	}
}

void CRobloxApp::savePlacement()
{
	RBX::Platform::Window& window = mainWindow();
#ifdef _WIN32
	WINDOWPLACEMENT windowPos;
	windowPos.length = sizeof(windowPos);
	if (GetWindowPlacement(reinterpret_cast<HWND>(window.handle()), &windowPos)) {
		if (windowPos.showCmd != SW_SHOWMAXIMIZED) {
			windowPos.showCmd = SW_SHOWNORMAL;
		}
		const uint8_t* bytes = reinterpret_cast<const uint8_t*>(&windowPos);
		Profile::WriteProfileBinary("Settings", "CMainFrameV2", std::vector<uint8_t>(bytes, bytes + sizeof(windowPos)));
	}
#else
	WindowPlacement windowPos = {};
	std::vector<uint8_t> placement;
	if (window.maximized() && Profile::GetProfileBinary("Settings", "CMainFrameV2", placement) &&
		placement.size() == sizeof(windowPos)) {
		std::memcpy(&windowPos, placement.data(), sizeof(windowPos));
	}
	else {
		window.position(windowPos.x, windowPos.y);
		window.size(windowPos.width, windowPos.height);
	}
	windowPos.maximized = window.maximized();
	const uint8_t* bytes = reinterpret_cast<const uint8_t*>(&windowPos);
	Profile::WriteProfileBinary("Settings", "CMainFrameV2", std::vector<uint8_t>(bytes, bytes + sizeof(windowPos)));
#endif
}

void CRobloxApp::warning(const std::string& title, const std::string& text)
{
	SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_WARNING, title.c_str(), text.c_str(), nullptr);
}

void CRobloxApp::quit()
{
	m_running = false;
}

void CRobloxApp::initialUpdate()
{
	m_view->initialUpdate(m_document->workspace());
	mainWindow().setTitle(appTitle);
}

bool CRobloxApp::initInstance(int argc, char** argv)
{
	try {
		RBX::StandardOut::singleton()->print(RBX::MESSAGE_INFO, "Ventus InitInstance");

		m_errorUploader.reset(new ErrorUploader());

		m_version = fileVersionString();

#ifdef _WIN32
		{
			DWORD crashReport = 1;
			HKEY key;
			if (RegOpenKeyExA(HKEY_CURRENT_USER, "Software\\OpenRBX", 0, KEY_READ, &key) == ERROR_SUCCESS) {
				DWORD size = sizeof(crashReport);
				DWORD type;
				RegQueryValueExA(key, "CrashReport", nullptr, &type, reinterpret_cast<LPBYTE>(&crashReport), &size);
				RegCloseKey(key);
			}
			if (crashReport) {
				m_logManager->WriteCrashDump();
			}
		}
#endif

		const bool launched = argc > 1 && UrlProtocol::matches(argv[1]);
		CRobloxCommandLineInfo commandLine(launched ? 1 : argc, argv);
		if (launched) {
			commandLine.scripts.push_back(UrlProtocol::scriptUrl(argv[1]));
		}
		if (commandLine.shellCommand == CRobloxCommandLineInfo::AppUnregister) {
			UrlProtocol::remove();
#ifdef _WIN32
			unregisterProtocolHandler();
#endif
			return false;
		}
		const bool opening = commandLine.shellCommand == CRobloxCommandLineInfo::FileNew ||
							 commandLine.shellCommand == CRobloxCommandLineInfo::FileOpen;
		if (opening || commandLine.shellCommand == CRobloxCommandLineInfo::AppRegister) {
#ifdef _WIN32
			registerProtocolHandler();
#else
			UrlProtocol::install();
#endif
		}
		if (!opening) {
			return false;
		}
		m_baseUrl = commandLine.baseUrl;

		RBX::Profiling::init(true);

		static RBX::FactoryRegistrator registrator;
		RBX::Network::API::init(m_version.c_str());

		const char* basePath = SDL_GetBasePath();
		if (!basePath) {
			throw std::runtime_error(SDL_GetError());
		}
		loadAppSettings(basePath, m_baseUrl);
		if (m_baseUrl.empty()) {
			m_baseUrl = extractUrlOrigin(commandLine.joinScriptUrl);
			if (m_baseUrl.empty()) {
				m_baseUrl = extractUrlOrigin(commandLine.authUrl);
			}
			if (!m_baseUrl.empty()) {
				RBX::Http::setTrustedBaseUrl(m_baseUrl);
			}
		}

		if (!commandLine.authTicket.empty()) {
			std::string negotiateUrl = commandLine.authUrl;
			if (negotiateUrl.empty() && !m_baseUrl.empty()) {
				negotiateUrl = m_baseUrl + "/Login/Negotiate.ashx";
			}
			if (!negotiateUrl.empty()) {
				std::string host = extractUrlHost(negotiateUrl);
				RBX::StandardOut::singleton()->print(
					RBX::MESSAGE_INFO, "Negotiating authentication via %s", negotiateUrl.c_str()
				);
				AuthenticationNegotiator authenticator(host.c_str());
				std::string negotiateResponse = authenticator.negotiate(
					negotiateUrl.c_str(), commandLine.authTicket.c_str()
				);
				if (negotiateResponse.empty()) {
					RBX::StandardOut::singleton()->print(
						RBX::MESSAGE_WARNING, "Authentication negotiation returned empty response"
					);
				}
			}
		}

		postMachineConfiguration(m_baseUrl);

#if !defined(_WIN32) && !defined(__EMSCRIPTEN__)
		SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "x11");
#endif
		m_video.reset(new RBX::Platform::Video(RBX::Platform::WindowMode::TopLevel));
#if !defined(_WIN32) && !defined(__EMSCRIPTEN__)
		WebBrowser::hookEvents();
#endif
		m_document.reset(new CRobloxDoc(*this));
		m_view.reset(new CRobloxView(*this));
		if (!m_view->create()) {
			return false;
		}
		if (Profile::GetProfileInt("Settings", "fullscreen", 0) == 1) {
			setFullScreen(true);
		}
		m_running = true;

		if (commandLine.shellCommand == CRobloxCommandLineInfo::FileOpen
				? !m_document->openDocument(commandLine.fileName)
				: !m_document->newDocument()) {
			return false;
		}
		initialUpdate();

		std::vector<std::string> startupScripts;
		if (!commandLine.joinScriptUrl.empty()) {
			startupScripts.push_back(commandLine.joinScriptUrl);
		}
		startupScripts.insert(startupScripts.end(), commandLine.scripts.begin(), commandLine.scripts.end());

		return std::all_of(startupScripts.begin(), startupScripts.end(), [this](const std::string& script) {
			return m_document->executeScriptFile(script);
		});
	}
	catch (std::exception& e) {
		RBX::StandardOut::singleton()->print(RBX::MESSAGE_ERROR, e);
		SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, appTitle, e.what(), nullptr);
	}

	return false;
}

bool CRobloxApp::onIdle(double& waitSeconds)
{
	m_video->pump();
	WebBrowser::pump();
	CRobloxWnd::updateInput();
	if (m_video->quitRequested()) {
		m_running = false;
	}
	runPosted();
	if (!m_running) {
		return false;
	}

	uint64_t now = SDL_GetTicks();
	if (now >= m_nextTimer) {
		m_view->window()->OnTimer();
		m_nextTimer = now + timerInterval;
	}

	waitSeconds = static_cast<double>(m_nextTimer - now) / 1000.0;
	double wait = 0.0;
	if (CRobloxWnd::hasActiveWindow() && CRobloxWnd::renderIdle(wait)) {
		waitSeconds = std::min(waitSeconds, std::max(0.0, wait));
	}
	if (WebBrowser::needsPump()) {
		waitSeconds = std::min(waitSeconds, static_cast<double>(webBrowserPumpInterval) / 1000.0);
	}
	return true;
}

#ifdef __EMSCRIPTEN__
void CRobloxApp::idle()
{
	double waitSeconds = 0.0;
	if (m_running && onIdle(waitSeconds)) {
		const uint64_t now = SDL_GetTicks();
		int timeout = waitSeconds > 0.0 ? static_cast<int>(waitSeconds * 1000.0) + 1 : 0;
		m_video->defer(
			timeout > 0 ? timeout : static_cast<int>(std::max(m_nextTimer, now) - now), timeout == 0, [this]() {
				idle();
			}
		);
		return;
	}

	m_impersonator.reset();
	exitInstance();
	emscripten_force_exit(0);
}
#endif

int CRobloxApp::run(int argc, char** argv)
{
	m_logManager.reset(new MainLogManager("Ventus"));

#ifdef __EMSCRIPTEN__
	if (initInstance(argc, argv)) {
		m_impersonator.reset(new RBX::Security::Impersonator(RBX::Security::LocalGUI));
		m_nextTimer = SDL_GetTicks() + timerInterval;
		idle();
		return 0;
	}
	exitInstance();
	emscripten_force_exit(0);
#else
	if (initInstance(argc, argv)) {
		RBX::Security::Impersonator impersonate(RBX::Security::LocalGUI);

		m_nextTimer = SDL_GetTicks() + timerInterval;
		double waitSeconds = 0.0;
		while (m_running && onIdle(waitSeconds)) {
			if (waitSeconds > 0.0025) {
				m_video->wait(static_cast<int>((waitSeconds - 0.002) * 1000.0));
			}
			else if (waitSeconds > 0.00005) {
				SDL_DelayPrecise(static_cast<Uint64>(waitSeconds * 1e9));
			}
		}
	}
	exitInstance();
	return 0;
#endif
}

void CRobloxApp::exitInstance()
{
	RBX::StandardOut::singleton()->print(RBX::MESSAGE_INFO, "Ventus ExitInstance");

	m_frames.clear();
	if (m_view) {
		if (m_view->window() && m_view->window()->window()) {
			Profile::WriteProfileInt("Settings", "fullscreen", isFullScreen());
			if (!isFullScreen()) {
				savePlacement();
			}
		}
		m_view->destroy();
		m_view.reset();
	}
	if (m_document) {
		m_document->deleteContents();
		m_document.reset();
	}
	{
		std::scoped_lock lock(m_postedMutex);
		m_posted.clear();
	}
#ifdef _WIN32
	::TerminateProcess(::GetCurrentProcess(), 0);
#endif
	m_video.reset();
}

#ifdef __EMSCRIPTEN__
static std::vector<std::string> arguments;

static void deviceRequested()
{
	static CRobloxApp app;
	std::vector<char*> argv;
	for (std::string& argument : arguments) {
		argv.push_back(argument.data());
	}
	app.run(static_cast<int>(argv.size()), argv.data());
}

int main(int argc, char* argv[])
{
	arguments.assign(argv, argv + argc);
	RBX::Gpu::requestDevice(deviceRequested);
	emscripten_exit_with_live_runtime();
}
#else
int main(int argc, char* argv[])
{
	CRobloxApp app;
	return app.run(argc, argv);
}
#endif
