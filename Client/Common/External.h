#ifndef EXTERNAL_H
#define EXTERNAL_H

#include "reflection/type.h"

#include <map>
#include <memory>
#include <nlohmann/json.hpp>
#include <stdexcept>
#include <string>
#include <vector>

class CExternalObjects;

class CExternal
{
public:
	enum MemberKind
	{
		Method,
		Property,
	};

	virtual ~CExternal() = default;

	virtual std::map<std::string, MemberKind> GetMembers() const = 0;
	virtual nlohmann::json Get(const std::string& name, const std::string& siteUrl, CExternalObjects& objects);
	virtual nlohmann::json Call(
		const std::string& name, const nlohmann::json& args, const std::string& siteUrl, CExternalObjects& objects
	);

	static std::runtime_error comError(const std::string& message);
	static void checkSiteTrust(const std::string& siteUrl);
	static nlohmann::json undefined();
	static std::string stringArgument(const nlohmann::json& args, size_t index);
	static int intArgument(const nlohmann::json& args, size_t index);
	static std::vector<RBX::Reflection::Value> arguments(const nlohmann::json& args, size_t first);
};

class CExternalObjects
{
public:
	explicit CExternalObjects(std::shared_ptr<CExternal> root);

	std::string Dispatch(const std::string& request, const std::string& siteUrl);
	nlohmann::json Wrap(std::shared_ptr<CExternal> object);

	static nlohmann::json SafeArray(nlohmann::json values);
	static std::string Encode(const nlohmann::json& value);

private:
	CExternal* Find(int id) const;

	std::map<int, std::shared_ptr<CExternal>> m_objects;
	int m_nextId;
};

#endif // EXTERNAL_H
