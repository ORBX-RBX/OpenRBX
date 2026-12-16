#include "CommandLineInfo.h"

#include "util/standardout.h"

#include <algorithm>
#include <cctype>
#include <string_view>

namespace {

int hexValue(char c)
{
	if (c >= '0' && c <= '9') {
		return c - '0';
	}
	if (c >= 'a' && c <= 'f') {
		return 10 + (c - 'a');
	}
	if (c >= 'A' && c <= 'F') {
		return 10 + (c - 'A');
	}
	return -1;
}

bool equalsIgnoreCase(std::string_view left, std::string_view right)
{
	return std::ranges::equal(left, right, [](char a, char b) {
		return std::tolower(static_cast<unsigned char>(a)) == std::tolower(static_cast<unsigned char>(b));
	});
}

bool startsWithIgnoreCase(std::string_view value, std::string_view prefix)
{
	return value.size() >= prefix.size() && equalsIgnoreCase(value.substr(0, prefix.size()), prefix);
}

} // namespace

std::string CRobloxCommandLineInfo::urlDecode(std::string_view input)
{
	std::string result;
	result.reserve(input.size());
	for (std::size_t i = 0; i < input.size(); ++i) {
		if (input[i] == '%' && i + 2 < input.size()) {
			int hi = hexValue(input[i + 1]);
			int lo = hexValue(input[i + 2]);
			if (hi >= 0 && lo >= 0) {
				result.push_back(static_cast<char>((hi << 4) | lo));
				i += 2;
				continue;
			}
		}
		result.push_back(input[i]);
	}
	return result;
}

CRobloxCommandLineInfo::CRobloxCommandLineInfo(int argc, char** argv)
{
	if (argc > 0) {
		std::string commandLine;
		for (int i = 0; i < argc; i++) {
			if (i != 0) {
				commandLine += " ";
			}
			commandLine += argv[i];
		}
		RBX::StandardOut::singleton()->print(RBX::MESSAGE_INFO, "%s", commandLine.c_str());
	}

	for (int i = 1; i < argc; i++) {
		const char* param = argv[i];
		bool expectingValue =
			m_expectBaseUrl || m_expectScript || m_expectAuthUrl || m_expectAuthTicket || m_expectJoinScriptUrl;
#ifdef _WIN32
		bool flag = !expectingValue && (param[0] == '-' || param[0] == '/');
#else
		bool flag = !expectingValue && param[0] == '-';
#endif
		if (flag) {
			param++;
		}
		parseParam(param, flag);
	}

	if (shellCommand == FileNew && !fileName.empty()) {
		shellCommand = FileOpen;
	}
}

bool CRobloxCommandLineInfo::parseProtocolUri(std::string_view param)
{
	while (!param.empty() && std::isspace(static_cast<unsigned char>(param.front()))) {
		param.remove_prefix(1);
	}
	while (!param.empty() && std::isspace(static_cast<unsigned char>(param.back()))) {
		param.remove_suffix(1);
	}

	constexpr std::string_view ventusScheme = "ventus-player:";
	constexpr std::string_view primaryScheme = "openrbx-player:";
	constexpr std::string_view fallbackScheme = "roblox-player:";
	if (startsWithIgnoreCase(param, ventusScheme)) {
		param.remove_prefix(ventusScheme.size());
	}
	else if (startsWithIgnoreCase(param, primaryScheme)) {
		param.remove_prefix(primaryScheme.size());
	}
	else if (startsWithIgnoreCase(param, fallbackScheme)) {
		param.remove_prefix(fallbackScheme.size());
	}
	else {
		return false;
	}
	if (param.starts_with("//")) {
		param.remove_prefix(2);
	}
	while (!param.empty() && param.back() == '/') {
		param.remove_suffix(1);
	}

	std::size_t pos = 0;
	while (pos <= param.size()) {
		std::size_t next = param.find('+', pos);
		std::string_view token =
			(next == std::string_view::npos) ? param.substr(pos) : param.substr(pos, next - pos);
		if (std::size_t colon = token.find(':'); colon != std::string_view::npos) {
			std::string_view key = token.substr(0, colon);
			std::string value = urlDecode(token.substr(colon + 1));

			if (equalsIgnoreCase(key, "launchmode")) {
				launchMode = std::move(value);
			}
			else if (equalsIgnoreCase(key, "gameinfo")) {
				authTicket = std::move(value);
			}
			else if (equalsIgnoreCase(key, "placelauncherurl")) {
				joinScriptUrl = std::move(value);
			}
			else if (equalsIgnoreCase(key, "authurl") || equalsIgnoreCase(key, "authenticationurl")) {
				authUrl = std::move(value);
			}
			else if (equalsIgnoreCase(key, "baseurl")) {
				if (baseUrl.empty()) {
					baseUrl = std::move(value);
				}
			}
		}

		if (next == std::string_view::npos) {
			break;
		}
		pos = next + 1;
	}

	return true;
}

void CRobloxCommandLineInfo::parseParam(const char* param, bool flag)
{
	if (m_expectBaseUrl) {
		baseUrl = param;
		m_expectBaseUrl = false;
		return;
	}

	if (m_expectScript) {
		scripts.push_back(param);
		m_expectScript = false;
		return;
	}

	if (m_expectAuthUrl) {
		authUrl = param;
		m_expectAuthUrl = false;
		return;
	}

	if (m_expectAuthTicket) {
		authTicket = param;
		m_expectAuthTicket = false;
		return;
	}

	if (m_expectJoinScriptUrl) {
		std::string_view value(param);
		if (startsWithIgnoreCase(value, "http%3a") || startsWithIgnoreCase(value, "https%3a")) {
			joinScriptUrl = urlDecode(value);
		}
		else {
			joinScriptUrl = param;
		}
		m_expectJoinScriptUrl = false;
		return;
	}

	if (!flag) {
		if (parseProtocolUri(param)) {
			return;
		}
		if (fileName.empty()) {
			fileName = param;
		}
		else if (shellCommand == FilePrintTo && printerName.empty()) {
			printerName = param;
		}
		else if (shellCommand == FilePrintTo && driverName.empty()) {
			driverName = param;
		}
		else if (shellCommand == FilePrintTo && portName.empty()) {
			portName = param;
		}
		return;
	}

	std::string_view name(param);
	auto is = [name](std::string_view value) { return equalsIgnoreCase(name, value); };

	if (is("No3D")) {
		no3D = true;
	}
	else if (is("Browser")) {
		browser = true;
	}
	else if (is("BaseUrl")) {
		m_expectBaseUrl = true;
	}
	else if (is("Script")) {
		m_expectScript = true;
	}
	else if (is("a") || is("authUrl")) {
		m_expectAuthUrl = true;
	}
	else if (is("t") || is("ticket")) {
		m_expectAuthTicket = true;
	}
	else if (is("j") || is("joinScriptUrl")) {
		m_expectJoinScriptUrl = true;
	}
	else if (is("pt")) {
		shellCommand = FilePrintTo;
	}
	else if (is("p")) {
		shellCommand = FilePrint;
	}
	else if (is("Unregister") || is("Unregserver")) {
		shellCommand = AppUnregister;
	}
	else if (is("Register") || is("Regserver")) {
		shellCommand = AppRegister;
	}
	else if (is("dde")) {
		shellCommand = FileDDE;
	}
	else if (is("Embedding")) {
		runEmbedded = true;
	}
	else if (is("Automation")) {
		runAutomated = true;
	}
}
