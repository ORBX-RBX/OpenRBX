#ifndef BROWSERVIEWEXTERNAL_H
#define BROWSERVIEWEXTERNAL_H

#include "App.h"
#include "External.h"

class CBrowserViewExternal : public CExternal
{
public:
	CBrowserViewExternal(CApp::Host& app, bool isRobloxIDE) : m_app(app), m_isRobloxIDE(isRobloxIDE) {}

	std::map<std::string, MemberKind> GetMembers() const override;
	nlohmann::json Get(const std::string& name, const std::string& siteUrl, CExternalObjects& objects) override;
	nlohmann::json Call(
		const std::string& name, const nlohmann::json& args, const std::string& siteUrl, CExternalObjects& objects
	) override;

private:
	CApp::Host& m_app;
	bool m_isRobloxIDE;
};

#endif // BROWSERVIEWEXTERNAL_H
