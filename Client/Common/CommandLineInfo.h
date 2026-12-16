#ifndef COMMANDLINEINFO_H
#define COMMANDLINEINFO_H

#include <string>
#include <string_view>
#include <vector>

class CRobloxCommandLineInfo
{
public:
	enum ShellCommand
	{
		FileNew,
		FileOpen,
		FilePrint,
		FilePrintTo,
		FileDDE,
		AppRegister,
		AppUnregister,
	};

	CRobloxCommandLineInfo(int argc, char** argv);

	static std::string urlDecode(std::string_view input);

	ShellCommand shellCommand = FileNew;
	std::string fileName;
	std::string printerName;
	std::string driverName;
	std::string portName;
	std::string baseUrl;
	std::string launchMode;
	std::string authUrl;
	std::string authTicket;
	std::string joinScriptUrl;
	bool runEmbedded = false;
	bool runAutomated = false;
	bool browser = false;
	bool no3D = false;
	std::vector<std::string> scripts;

private:
	void parseParam(const char* param, bool flag);
	bool parseProtocolUri(std::string_view param);

	bool m_expectBaseUrl = false;
	bool m_expectScript = false;
	bool m_expectAuthUrl = false;
	bool m_expectAuthTicket = false;
	bool m_expectJoinScriptUrl = false;
};

#endif // COMMANDLINEINFO_H
