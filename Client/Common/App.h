#ifndef APP_H
#define APP_H

#include "External.h"

#include <memory>
#include <string>

class CWorkspace;
class ErrorUploader;
class MainLogManager;

class CApp : public CExternal
{
public:
	class Host
	{
	public:
		virtual const std::string& version() const = 0;
		virtual MainLogManager& logManager() = 0;
		virtual ErrorUploader& errorUploader() = 0;
		virtual std::string siteBaseUrl() const = 0;
		virtual bool launchIDE() = 0;
		virtual std::shared_ptr<CWorkspace> playWorkspace() = 0;

	protected:
		~Host() = default;
	};

	explicit CApp(Host& host) : m_host(host) {}

	std::map<std::string, MemberKind> GetMembers() const override;
	nlohmann::json Get(const std::string& name, const std::string& siteUrl, CExternalObjects& objects) override;
	nlohmann::json Call(
		const std::string& name, const nlohmann::json& args, const std::string& siteUrl, CExternalObjects& objects
	) override;

private:
	Host& m_host;
};

#endif // APP_H
