#include "External.h"

#include "util/Http.h"
#include "util/standardout.h"

#include <G3D/format.h>
#include <cmath>
#include <limits>

std::runtime_error CExternal::comError(const std::string& message)
{
	RBX::StandardOut::singleton()->print(RBX::MESSAGE_ERROR, "%s", message.c_str());
	return std::runtime_error(message);
}

void CExternal::checkSiteTrust(const std::string& siteUrl)
{
	if (siteUrl.empty()) {
		return;
	}

	if (!RBX::Http::trustCheck(siteUrl.c_str())) {
		throw comError(G3D::format("Untrusted Site: %s", siteUrl.c_str()));
	}
}

nlohmann::json CExternal::undefined()
{
	return nlohmann::json(nlohmann::json::value_t::discarded);
}

std::string CExternal::stringArgument(const nlohmann::json& args, size_t index)
{
	if (index < args.size() && args[index].is_string()) {
		return args[index].get<std::string>();
	}
	return std::string();
}

int CExternal::intArgument(const nlohmann::json& args, size_t index)
{
	if (index >= args.size() || !args[index].is_number()) {
		return 0;
	}
	double number = args[index].get<double>();
	if (std::abs(number) > std::numeric_limits<int>::max() || number != std::trunc(number)) {
		return 0;
	}
	return static_cast<int>(number);
}

static RBX::Reflection::Value toReflectionValue(const nlohmann::json& value, size_t index)
{
	switch (value.type()) {
	case nlohmann::json::value_t::number_integer:
	case nlohmann::json::value_t::number_unsigned:
	case nlohmann::json::value_t::number_float: {
		double number = value.get<double>();
		if (std::abs(number) <= std::numeric_limits<int>::max() &&
			number == static_cast<double>(static_cast<int>(number))) {
			return static_cast<int>(number);
		}
		return static_cast<float>(number);
	}
	case nlohmann::json::value_t::string:
		return value.get<std::string>();
	case nlohmann::json::value_t::boolean:
		return value.get<bool>();
	case nlohmann::json::value_t::null:
		return RBX::Reflection::Value();
	default:
		throw std::runtime_error(G3D::format("Invalid argument %d VT_TYPE=%d", (int) index + 1, 9));
	}
}

std::vector<RBX::Reflection::Value> CExternal::arguments(const nlohmann::json& args, size_t first)
{
	std::vector<RBX::Reflection::Value> result;
	for (size_t i = first; i < args.size() && i < first + 4; i++) {
		result.push_back(toReflectionValue(args[i], result.size()));
	}
	return result;
}

nlohmann::json CExternal::Get(const std::string& name, const std::string& siteUrl, CExternalObjects& objects)
{
	throw std::runtime_error(G3D::format("Unknown name %s", name.c_str()));
}

nlohmann::json CExternal::Call(
	const std::string& name, const nlohmann::json& args, const std::string& siteUrl, CExternalObjects& objects
)
{
	throw std::runtime_error(G3D::format("Unknown name %s", name.c_str()));
}

nlohmann::json CExternalObjects::SafeArray(nlohmann::json values)
{
	return {{"__rbxsafearray", std::move(values)}};
}

std::string CExternalObjects::Encode(const nlohmann::json& value)
{
	return value.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
}

CExternalObjects::CExternalObjects(std::shared_ptr<CExternal> root) : m_nextId(1)
{
	m_objects[0] = std::move(root);
}

CExternal* CExternalObjects::Find(int id) const
{
	auto it = m_objects.find(id);
	return it != m_objects.end() ? it->second.get() : nullptr;
}

static nlohmann::json memberTable(const CExternal& object)
{
	nlohmann::json members = nlohmann::json::object();
	for (auto& [name, kind] : object.GetMembers()) {
		members[name] = kind == CExternal::Method ? "method" : "property";
	}
	return members;
}

nlohmann::json CExternalObjects::Wrap(std::shared_ptr<CExternal> object)
{
	if (!object) {
		return nullptr;
	}

	nlohmann::json members = memberTable(*object);
	int id = m_nextId++;
	m_objects[id] = std::move(object);
	return {{"__rbxobject", id}, {"members", std::move(members)}};
}

std::string CExternalObjects::Dispatch(const std::string& request, const std::string& siteUrl)
{
	nlohmann::json response = nlohmann::json::object();
	try {
		nlohmann::json call = nlohmann::json::parse(request, nullptr, false);
		if (!call.is_object()) {
			call = nlohmann::json::object();
		}
		std::string kind = call.value("kind", std::string());
		int id = CExternal::intArgument(nlohmann::json::array({call.value("object", nlohmann::json())}), 0);
		CExternal* object = Find(id);
		if (object == nullptr) {
			throw std::runtime_error("Object has been released");
		}

		nlohmann::json value = CExternal::undefined();
		std::string name = call.value("name", std::string());
		if (kind == "members") {
			value = memberTable(*object);
		}
		else if (kind == "get") {
			value = object->Get(name, siteUrl, *this);
		}
		else if (kind == "call") {
			nlohmann::json args =
				call.contains("args") && call["args"].is_array() ? call["args"] : nlohmann::json::array();
			value = object->Call(name, args, siteUrl, *this);
		}
		else if (kind == "release") {
			if (id != 0) {
				m_objects.erase(id);
			}
			value = nullptr;
		}
		if (!value.is_discarded()) {
			response["value"] = std::move(value);
		}
	}
	catch (std::exception& e) {
		response = {{"error", std::string(e.what())}};
	}
	return Encode(response);
}
