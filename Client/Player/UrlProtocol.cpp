#include "UrlProtocol.h"

#include "util/Http.h"

#include <G3D/format.h>
#include <algorithm>
#include <cctype>
#include <stdexcept>
#include <string_view>

#ifdef _WIN32
#include <windows.h>
#elif !defined(__EMSCRIPTEN__)
#include <SDL3/SDL_process.h>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#endif

namespace UrlProtocol {

static const std::string_view scheme = "openrbx-player:";

bool matches(const char* argument)
{
	std::string_view url(argument);
	if (url.size() < scheme.size() + 2) {
		return false;
	}
	return std::ranges::equal(url.substr(0, scheme.size()), scheme, [](char left, char right) {
			   return std::tolower(static_cast<unsigned char>(left)) == right;
		   }) &&
		   url.substr(scheme.size(), 2) == "//";
}

std::string scriptUrl(const char* argument)
{
	std::string url = "https:" + std::string(argument + scheme.size());
	if (!RBX::Http::isJoinScript(url.c_str())) {
		throw std::runtime_error(G3D::format("Untrusted Url: %s", argument));
	}
	return url;
}

#ifdef _WIN32

static const char* const classKey = "Software\\Classes\\openrbx-player";
static const char* const commandKey = "Software\\Classes\\openrbx-player\\shell\\open\\command";

static void setValue(const char* key, const char* name, const std::string& value)
{
	RegSetKeyValueA(HKEY_CURRENT_USER, key, name, REG_SZ, value.c_str(), static_cast<DWORD>(value.size() + 1));
}

void install()
{
	char path[MAX_PATH];
	DWORD length = GetModuleFileNameA(nullptr, path, sizeof(path));
	if (length == 0 || length == sizeof(path) || std::string_view(path, length).contains('%')) {
		return;
	}

	setValue(classKey, nullptr, "URL:OpenRBX Player");
	setValue(classKey, "URL Protocol", "");
	setValue(commandKey, nullptr, '"' + std::string(path) + "\" \"%1\"");
}

void remove()
{
	RegDeleteTreeA(HKEY_CURRENT_USER, classKey);
}

#elif defined(__EMSCRIPTEN__)

void install()
{
}

void remove()
{
}

#else

static const char* const entryName = "openrbx-player.desktop";

static std::filesystem::path entryPath()
{
	const char* dataHome = std::getenv("XDG_DATA_HOME");
	if (dataHome && *dataHome) {
		return std::filesystem::path(dataHome) / "applications" / entryName;
	}
	const char* home = std::getenv("HOME");
	if (home && *home) {
		return std::filesystem::path(home) / ".local" / "share" / "applications" / entryName;
	}
	return std::filesystem::path();
}

void install()
{
	std::filesystem::path path = entryPath();
	std::error_code error;
	std::string program = std::filesystem::read_symlink("/proc/self/exe", error).string();
	if (path.empty() || error || std::ranges::any_of(program, [](unsigned char c) { return std::iscntrl(c); })) {
		return;
	}

	std::string command;
	for (char c : program) {
		if (c == '\\') {
			command += "\\\\\\";
		}
		else if (std::strchr("\"`$", c)) {
			command += "\\\\";
		}
		else if (c == '%') {
			command += '%';
		}
		command += c;
	}

	std::string entry = "[Desktop Entry]\nType=Application\nName=OpenRBX Player\nExec=\"" + command +
						"\" %u\nNoDisplay=true\nMimeType=x-scheme-handler/openrbx-player;\n";

	{
		std::ifstream current(path, std::ios::binary);
		if (current &&
			std::string(std::istreambuf_iterator<char>(current), std::istreambuf_iterator<char>()) == entry) {
			return;
		}
	}

	std::filesystem::create_directories(path.parent_path(), error);
	std::ofstream file(path, std::ios::binary | std::ios::trunc);
	file << entry;
	file.close();
	if (!file) {
		return;
	}

	const char* arguments[] = {"xdg-mime", "default", entryName, "x-scheme-handler/openrbx-player", nullptr};
	int result = -1;
	if (SDL_Process* process = SDL_CreateProcess(arguments, false)) {
		SDL_WaitProcess(process, true, &result);
		SDL_DestroyProcess(process);
	}
	if (result != 0) {
		std::filesystem::remove(path, error);
	}
}

void remove()
{
	std::filesystem::path path = entryPath();
	if (!path.empty()) {
		std::error_code error;
		std::filesystem::remove(path, error);
	}
}

#endif

} // namespace UrlProtocol
