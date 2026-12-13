#include "BrowserViewExternal.h"

std::map<std::string, CExternal::MemberKind> CBrowserViewExternal::GetMembers() const
{
	return {{"IsRobloxIDE", Property}, {"GetApp", Method}};
}

nlohmann::json CBrowserViewExternal::Get(const std::string& name, const std::string& siteUrl, CExternalObjects& objects)
{
	if (name == "IsRobloxIDE") {
		return m_isRobloxIDE;
	}
	return CExternal::Get(name, siteUrl, objects);
}

nlohmann::json CBrowserViewExternal::Call(
	const std::string& name, const nlohmann::json& args, const std::string& siteUrl, CExternalObjects& objects
)
{
	if (name == "GetApp") {
		return objects.Wrap(std::make_shared<CApp>(m_app));
	}
	return CExternal::Call(name, args, siteUrl, objects);
}
