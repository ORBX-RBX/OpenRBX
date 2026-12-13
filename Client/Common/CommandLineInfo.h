#ifndef COMMANDLINEINFO_H
#define COMMANDLINEINFO_H

#include <string>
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

	ShellCommand shellCommand = FileNew;
	std::string fileName;
	std::string printerName;
	std::string driverName;
	std::string portName;
	std::string baseUrl;
	bool runEmbedded = false;
	bool runAutomated = false;
	bool browser = false;
	bool no3D = false;
	std::vector<std::string> scripts;

private:
	void parseParam(const char* param, bool flag);

	bool m_expectBaseUrl = false;
	bool m_expectScript = false;
};

#endif // COMMANDLINEINFO_H
