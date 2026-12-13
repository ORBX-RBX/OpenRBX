#include "Content.h"

#include "util/ContentProvider.h"
#include "util/Http.h"

#include <G3D/format.h>

std::map<std::string, CExternal::MemberKind> CContent::GetMembers() const
{
	return {{"Upload", Method}};
}

nlohmann::json CContent::Call(
	const std::string& name, const nlohmann::json& args, const std::string& siteUrl, CExternalObjects& objects
)
{
	if (name == "Upload") {
		std::string url = stringArgument(args, 0);
		if (!RBX::Http::trustCheck(url.c_str())) {
			throw comError(G3D::format("Untrusted Url: %s", url.c_str()));
		}

		try {
			std::string response;
			RBX::Http(url.c_str()).post(m_stream, true, response);
		}
		catch (const std::exception& e) {
			throw comError(e.what());
		}
		return nullptr;
	}
	return CExternal::Call(name, args, siteUrl, objects);
}

nlohmann::json toJson(const RBX::Reflection::Value& value)
{
	if (value.isType<void>()) {
		return nullptr;
	}
	if (value.isType<int>()) {
		return value.cast<int>();
	}
	if (value.isType<bool>()) {
		return value.cast<bool>();
	}
	if (value.isType<float>()) {
		return value.cast<float>();
	}
	if (value.isType<double>()) {
		return value.cast<double>();
	}
	if (value.isType<std::string>()) {
		return value.cast<std::string>();
	}
	if (value.isType<RBX::ContentId>()) {
		return std::string(value.cast<RBX::ContentId>().c_str());
	}
	if (value.isType<std::vector<RBX::Reflection::Value>>()) {
		return toSafeArray(value.cast<const std::vector<RBX::Reflection::Value>&>());
	}
	return CExternal::undefined();
}

nlohmann::json toSafeArray(const std::vector<RBX::Reflection::Value>& values)
{
	nlohmann::json array = nlohmann::json::array();
	for (const RBX::Reflection::Value& value : values) {
		nlohmann::json item = toJson(value);
		array.push_back(item.is_discarded() ? nlohmann::json() : std::move(item));
	}
	return CExternalObjects::SafeArray(std::move(array));
}
