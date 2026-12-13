#include "CommandLineInfo.h"

#include "util/standardout.h"

#include <algorithm>
#include <cctype>
#include <string_view>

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
#ifdef _WIN32
		bool flag = param[0] == '-' || param[0] == '/';
#else
		bool flag = param[0] == '-';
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

	if (!flag) {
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
	auto is = [name](std::string_view value) {
		return std::ranges::equal(name, value, [](char left, char right) {
			return std::tolower(static_cast<unsigned char>(left)) == std::tolower(static_cast<unsigned char>(right));
		});
	};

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
