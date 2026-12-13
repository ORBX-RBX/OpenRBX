#include "LuaFunction.h"

#include "Content.h"
#include "script/ScriptContext.h"
#include "util/standardout.h"
#include "v8datamodel/DataModel.h"

std::map<std::string, CExternal::MemberKind> CLuaFunction::GetMembers() const
{
	return {{"Call", Method}, {"CallEx", Method}};
}

nlohmann::json CLuaFunction::Call(
	const std::string& name, const nlohmann::json& args, const std::string& siteUrl, CExternalObjects& objects
)
{
	if (name == "Call") {
		try {
			std::vector<RBX::Reflection::Value> values = arguments(args, 0);

			std::unique_ptr<std::vector<RBX::Reflection::Value>> results;
			{
				if (!dataModel) {
					throw std::runtime_error("DataModel is closed");
				}
				RBX::DataModel::Lock lock(dataModel);
				results = dataModel->create<RBX::ScriptContext>()->call(function, values);
			}

			if (results->size() > 0) {
				return toJson(results->front());
			}
			return nullptr;
		}
		catch (std::exception& e) {
			RBX::StandardOut::singleton()->print(RBX::MESSAGE_WARNING, "CLuaFunction::Call failed, %s", e.what());
			throw comError(e.what());
		}
	}

	return CExternal::Call(name, args, siteUrl, objects);
}
