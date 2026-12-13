#ifndef CONTENT_H
#define CONTENT_H

#include "External.h"
#include "reflection/type.h"

#include <sstream>
#include <vector>

class CContent : public CExternal
{
public:
	std::map<std::string, MemberKind> GetMembers() const override;
	nlohmann::json Call(
		const std::string& name, const nlohmann::json& args, const std::string& siteUrl, CExternalObjects& objects
	) override;

	std::stringstream m_stream;
};

nlohmann::json toJson(const RBX::Reflection::Value& value);
nlohmann::json toSafeArray(const std::vector<RBX::Reflection::Value>& values);

#endif // CONTENT_H
