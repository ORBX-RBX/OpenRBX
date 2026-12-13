#include "Profile.h"

#ifdef _WIN32
#include <windows.h>
#else
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#endif

namespace Profile {

#ifdef _WIN32
static HKEY openSectionKey(const std::string& section, bool create)
{
	std::string path = "Software\\OpenRBX";
	if (!section.empty()) {
		path += '\\' + section;
	}
	HKEY key = nullptr;
	LONG result = create ? RegCreateKeyExA(
							   HKEY_CURRENT_USER,
							   path.c_str(),
							   0,
							   nullptr,
							   REG_OPTION_NON_VOLATILE,
							   KEY_WRITE | KEY_READ,
							   nullptr,
							   &key,
							   nullptr
						   )
						 : RegOpenKeyExA(HKEY_CURRENT_USER, path.c_str(), 0, KEY_READ, &key);
	return result == ERROR_SUCCESS ? key : nullptr;
}

int GetProfileInt(const std::string& section, const std::string& entry, int defaultValue)
{
	HKEY key = openSectionKey(section, false);
	if (key == nullptr) {
		return defaultValue;
	}

	DWORD value;
	DWORD type;
	DWORD size = sizeof(value);
	LONG result = RegQueryValueExA(key, entry.c_str(), nullptr, &type, reinterpret_cast<LPBYTE>(&value), &size);
	RegCloseKey(key);
	if (result != ERROR_SUCCESS || type != REG_DWORD) {
		return defaultValue;
	}
	return static_cast<int>(value);
}

void WriteProfileInt(const std::string& section, const std::string& entry, int value)
{
	HKEY key = openSectionKey(section, true);
	if (key == nullptr) {
		return;
	}

	DWORD data = static_cast<DWORD>(value);
	RegSetValueExA(key, entry.c_str(), 0, REG_DWORD, reinterpret_cast<const BYTE*>(&data), sizeof(data));
	RegCloseKey(key);
}

bool GetProfileBinary(const std::string& section, const std::string& entry, std::vector<uint8_t>& data)
{
	HKEY key = openSectionKey(section, false);
	if (key == nullptr) {
		return false;
	}

	DWORD type;
	DWORD size = 0;
	LONG result = RegQueryValueExA(key, entry.c_str(), nullptr, &type, nullptr, &size);
	if (result != ERROR_SUCCESS || type != REG_BINARY) {
		RegCloseKey(key);
		return false;
	}

	data.resize(size);
	result = RegQueryValueExA(key, entry.c_str(), nullptr, &type, data.data(), &size);
	RegCloseKey(key);
	return result == ERROR_SUCCESS;
}

void WriteProfileBinary(const std::string& section, const std::string& entry, const std::vector<uint8_t>& data)
{
	HKEY key = openSectionKey(section, true);
	if (key == nullptr) {
		return;
	}

	RegSetValueExA(key, entry.c_str(), 0, REG_BINARY, data.data(), static_cast<DWORD>(data.size()));
	RegCloseKey(key);
}
#else
using Settings = std::map<std::string, std::string>;

static std::filesystem::path settingsPath()
{
	const char* configHome = std::getenv("XDG_CONFIG_HOME");
	if (configHome && *configHome) {
		return std::filesystem::path(configHome) / "OpenRBX" / "OpenRBXPlayer.ini";
	}
	const char* home = std::getenv("HOME");
	return std::filesystem::path(home ? home : ".") / ".config" / "OpenRBX" / "OpenRBXPlayer.ini";
}

static std::string settingsKey(const std::string& section, const std::string& entry)
{
	return section.empty() ? entry : section + '/' + entry;
}

static Settings readSettings()
{
	Settings settings;
	std::ifstream file(settingsPath());
	std::string section;
	std::string line;
	while (std::getline(file, line)) {
		if (line.size() >= 2 && line.front() == '[' && line.back() == ']') {
			section = line.substr(1, line.size() - 2);
		}
		else if (std::string::size_type separator = line.find('='); separator != std::string::npos) {
			settings[settingsKey(section, line.substr(0, separator))] = line.substr(separator + 1);
		}
	}
	return settings;
}

static void writeSettings(const Settings& settings)
{
	std::filesystem::path path = settingsPath();
	std::error_code error;
	std::filesystem::create_directories(path.parent_path(), error);

	std::map<std::string, std::map<std::string, std::string>> sections;
	for (const auto& [key, value] : settings) {
		std::string::size_type separator = key.find('/');
		if (separator == std::string::npos) {
			sections[std::string()][key] = value;
		}
		else {
			sections[key.substr(0, separator)][key.substr(separator + 1)] = value;
		}
	}

	std::ofstream file(path, std::ios::trunc);
	for (const auto& [section, entries] : sections) {
		if (!section.empty()) {
			file << '[' << section << "]\n";
		}
		for (const auto& [entry, value] : entries) {
			file << entry << '=' << value << '\n';
		}
	}
}

int GetProfileInt(const std::string& section, const std::string& entry, int defaultValue)
{
	Settings settings = readSettings();
	Settings::const_iterator value = settings.find(settingsKey(section, entry));
	if (value == settings.end()) {
		return defaultValue;
	}
	char* end = nullptr;
	long result = std::strtol(value->second.c_str(), &end, 10);
	return end != value->second.c_str() ? static_cast<int>(result) : defaultValue;
}

void WriteProfileInt(const std::string& section, const std::string& entry, int value)
{
	Settings settings = readSettings();
	settings[settingsKey(section, entry)] = std::to_string(value);
	writeSettings(settings);
}

bool GetProfileBinary(const std::string& section, const std::string& entry, std::vector<uint8_t>& data)
{
	Settings settings = readSettings();
	Settings::const_iterator value = settings.find(settingsKey(section, entry));
	if (value == settings.end() || value->second.size() % 2 != 0) {
		return false;
	}

	data.clear();
	for (std::string::size_type i = 0; i < value->second.size(); i += 2) {
		char* end = nullptr;
		std::string digits = value->second.substr(i, 2);
		unsigned long byte = std::strtoul(digits.c_str(), &end, 16);
		if (end != digits.c_str() + 2) {
			return false;
		}
		data.push_back(static_cast<uint8_t>(byte));
	}
	return true;
}

void WriteProfileBinary(const std::string& section, const std::string& entry, const std::vector<uint8_t>& data)
{
	static const char digits[] = "0123456789ABCDEF";

	std::string value;
	for (uint8_t byte : data) {
		value += digits[byte >> 4];
		value += digits[byte & 0xF];
	}

	Settings settings = readSettings();
	settings[settingsKey(section, entry)] = value;
	writeSettings(settings);
}
#endif

} // namespace Profile
