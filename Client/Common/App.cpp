#include "App.h"

#include "AuthenticationNegotiator.h"
#include "ErrorUploader.h"
#include "LogManager.h"
#include "Workspace.h"
#include "util/ContentProvider.h"
#include "util/standardout.h"
#include "v8datamodel/DebugSettings.h"

#ifdef _WIN32
#include <iphlpapi.h>
#include <windows.h>
#else
#include <ifaddrs.h>
#include <net/if.h>
#include <sys/socket.h>
#endif

static std::string hostName(const std::string& url)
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

std::map<std::string, CExternal::MemberKind> CApp::GetMembers() const
{
	return {
		{"CreateGame", Method},
		{"LaunchIDE", Method},
		{"Version", Property},
		{"ErrorReporting", Property},
		{"HasErrorFiles", Property},
		{"SendErrorFiles", Method},
		{"IsUploadingErrorFiles", Property},
		{"DeleteErrorFiles", Method},
		{"ClearFileCache", Method},
		{"ID", Property},
		{"RobloxAuthenticate", Method},
	};
}

nlohmann::json CApp::Get(const std::string& name, const std::string& siteUrl, CExternalObjects& objects)
{
	if (name == "Version") {
		return m_host.version();
	}
	if (name == "ErrorReporting") {
		return static_cast<int>(RBX::DebugSettings::singleton().errorReporting);
	}
	if (name == "HasErrorFiles") {
		return m_host.logManager().hasCrashLogs();
	}
	if (name == "IsUploadingErrorFiles") {
		return m_host.errorUploader().IsUploading();
	}
	if (name == "ID") {
#ifdef _WIN32
		IP_ADAPTER_INFO adapterInfo[100];
		DWORD bufferLength = sizeof(adapterInfo);
		DWORD result = GetAdaptersInfo(adapterInfo, &bufferLength);
		if (result != ERROR_SUCCESS) {
			throw comError("GetAdaptersInfo failed");
		}

		std::string id;
		if (bufferLength > 0) {
			std::unique_ptr<RBX::MD5Hasher> hasher(RBX::MD5Hasher::create());
			for (unsigned int i = 0; i < bufferLength / sizeof(IP_ADAPTER_INFO); i++) {
				hasher->addData(adapterInfo[i].AdapterName);
			}
			id = hasher->c_str();
		}
		return id;
#else
		ifaddrs* addresses = nullptr;
		if (getifaddrs(&addresses) != 0) {
			throw comError("getifaddrs failed");
		}

		std::string id;
		std::unique_ptr<RBX::MD5Hasher> hasher(RBX::MD5Hasher::create());
		bool found = false;
		for (ifaddrs* address = addresses; address; address = address->ifa_next) {
			if (address->ifa_addr && address->ifa_addr->sa_family == AF_PACKET &&
				!(address->ifa_flags & IFF_LOOPBACK)) {
				hasher->addData(address->ifa_name);
				found = true;
			}
		}
		freeifaddrs(addresses);
		if (found) {
			id = hasher->c_str();
		}
		return id;
#endif
	}
	return CExternal::Get(name, siteUrl, objects);
}

nlohmann::json CApp::Call(
	const std::string& name, const nlohmann::json& args, const std::string& siteUrl, CExternalObjects& objects
)
{
	if (name == "LaunchIDE") {
		if (!m_host.launchIDE()) {
			throw std::runtime_error("LaunchIDE failed");
		}
		return nullptr;
	}
	if (name == "SendErrorFiles") {
		m_host.errorUploader().Upload(stringArgument(args, 0).c_str(), false);
		return nullptr;
	}
	if (name == "ClearFileCache") {
		RBX::ContentProvider::singleton().clearFileCache();
		return nullptr;
	}
	if (name == "DeleteErrorFiles") {
		m_host.logManager().archiveCrashLogs();
		return nullptr;
	}
	if (name == "CreateGame") {
		try {
			checkSiteTrust(siteUrl);

			switch (intArgument(args, 0)) {
			case 0:
				return objects.Wrap(std::make_shared<CWorkspaceExternal>(std::make_shared<CWorkspace>()));
			case 2:
				return objects.Wrap(std::make_shared<CWorkspaceExternal>(m_host.playWorkspace()));
			default:
				throw comError("requested WindowType is invalid");
			}
		}
		catch (std::exception& e) {
			throw comError(e.what());
		}
	}
	if (name == "RobloxAuthenticate") {
		std::string url = stringArgument(args, 0);
		std::string ticket = stringArgument(args, 1);
		RBX::StandardOut::singleton()->print(
			RBX::MESSAGE_INFO, "CApp::RobloxAuthenticate %s %s", url.c_str(), ticket.c_str()
		);
		try {
			AuthenticationNegotiator authenticator(hostName(m_host.siteBaseUrl()).c_str());
			authenticator.negotiate(url.c_str(), ticket.c_str());
		}
		catch (std::exception& e) {
			throw comError(e.what());
		}
		return nullptr;
	}
	return CExternal::Call(name, args, siteUrl, objects);
}
