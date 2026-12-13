#ifndef LUAFUNCTION_H
#define LUAFUNCTION_H

#include "External.h"
#include "script/ThreadRef.h"

#include <memory>

namespace RBX {
class DataModel;
}

class CLuaFunction : public CExternal
{
public:
	std::map<std::string, MemberKind> GetMembers() const override;
	nlohmann::json Call(
		const std::string& name, const nlohmann::json& args, const std::string& siteUrl, CExternalObjects& objects
	) override;

	std::shared_ptr<RBX::DataModel> dataModel;
	RBX::Lua::FunctionRef function;
};

#endif // LUAFUNCTION_H
