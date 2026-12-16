#include "AppSettings.h"

#include "LogManager.h"
#include "RenderSettings.h"
#include "reflection/property.h"
#include "util/ContentProvider.h"
#include "util/Http.h"
#include "util/Log.h"
#include "util/Name.h"
#include "v8datamodel/DebugSettings.h"
#include "v8datamodel/GameSettings.h"
#include "v8datamodel/GlobalSettings.h"
#include "v8xml/XmlElement.h"
#include "v8xml/XmlSerializer.h"

#include <G3D/format.h>
#include <algorithm>
#include <cctype>
#include <exception>
#include <filesystem>
#include <fstream>
#include <memory>
#include <sstream>

#ifdef _WIN32
#include <windows.h>
#endif

static const RBX::Name& tagSettings = RBX::Name::declare("Settings", -1);
static const RBX::Name& tagSilentCrashReport = RBX::Name::declare("SilentCrashReport", -1);
static const RBX::Name& tagBaseUrl = RBX::Name::declare("BaseUrl", -1);
static const RBX::Name& tagContentFolder = RBX::Name::declare("ContentFolder", -1);

static void logProperty(RBX::Reflection::ConstProperty property)
{
	if (property.getDescriptor().hasStringValue()) {
		RBX::Log::current()->writeEntry(
			RBX::Log::Information,
			G3D::format(
				"\t\t%s.%s: %s",
				property.getDescriptor().category.c_str(),
				property.getName().c_str(),
				property.getStringValue().c_str()
			)
				.c_str()
		);
	}
}

static void logSettingsItem(std::shared_ptr<RBX::Instance> instance)
{
	RBX::Log::current()->writeEntry(RBX::Log::Information, G3D::format("\t%s", instance->getName().c_str()).c_str());
	std::for_each(instance->properties_begin(), instance->properties_end(), logProperty);
}

static void logGlobalSettings()
{
	RBX::Log::current()->writeEntry(
		RBX::Log::Information, G3D::format("GlobalSettings ---------------------------------------").c_str()
	);
	RBX::GlobalSettings::singleton()->visitChildren(logSettingsItem);
	RBX::Log::current()->writeEntry(
		RBX::Log::Information, G3D::format("End GlobalSettings -----------------------------------").c_str()
	);
}

static void writeProperty(
	const char* category, std::stringstream* stream, const RBX::Reflection::ConstProperty& property
)
{
	if (property.getDescriptor().category == category) {
		*stream << property.getName().c_str();
		*stream << ':';
		*stream << property.getStringValue();
		*stream << ';';
	}
}

static std::unique_ptr<XmlElement> readSettings(const std::filesystem::path& path)
{
	std::ifstream file(path, std::ios::binary);
	if (!file) {
		return nullptr;
	}

	try {
		TextXmlParser parser(file.rdbuf());
		std::unique_ptr<XmlElement> root = parser.parse();
		if (root && root->getTag() == tagSettings) {
			return root;
		}
	}
	catch (std::exception&) {
	}
	return nullptr;
}

void loadAppSettings(const std::string& directory, std::string& baseUrl)
{
	std::string contentFolder;
#ifdef _WIN32
	bool silentCrashReport = true;
	bool hasSilentCrashReport = false;
#endif
	if (std::unique_ptr<XmlElement> settings = readSettings(std::filesystem::path(directory) / "AppSettings.xml")) {
		for (const XmlElement* element = settings->firstChild(); element; element = element->nextSibling()) {
			std::string value;
			element->getValue(value);
#ifdef _WIN32
			if (element->getTag() == tagSilentCrashReport) {
				hasSilentCrashReport = true;
				silentCrashReport =
					value == "1" || std::ranges::equal(value, std::string_view("true"), [](char left, char right) {
						return std::tolower(static_cast<unsigned char>(left)) == right;
					});
				continue;
			}
#endif
			if (element->getTag() == tagBaseUrl) {
				if (baseUrl.empty()) {
					baseUrl = value;
				}
			}
			else if (element->getTag() == tagContentFolder) {
				contentFolder = value;
			}
		}
	}

#ifdef _WIN32
	if (!hasSilentCrashReport || silentCrashReport) {
		silentCrashReport = false;
		HKEY key;
		if (RegOpenKeyExA(HKEY_CURRENT_USER, "Software\\OpenRBX", 0, KEY_READ, &key) == ERROR_SUCCESS) {
			DWORD value;
			DWORD type;
			DWORD size = sizeof(value);
			if (RegQueryValueExA(key, "SilentCrashReport", nullptr, &type, reinterpret_cast<LPBYTE>(&value), &size) ==
					ERROR_SUCCESS &&
				type == REG_DWORD) {
				silentCrashReport = value != 0;
			}
			RegCloseKey(key);
		}
	}
	RobloxCrashReporter::silent = silentCrashReport;

	if (baseUrl.empty()) {
		HKEY key;
		if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, "Software\\OpenRBX", 0, KEY_READ, &key) == ERROR_SUCCESS) {
			char value[1024];
			DWORD length = sizeof(value);
			DWORD type;
			if (RegQueryValueExA(key, "BaseUrl", nullptr, &type, reinterpret_cast<LPBYTE>(value), &length) ==
					ERROR_SUCCESS &&
				type == REG_SZ) {
				baseUrl = value;
			}
			RegCloseKey(key);
		}
	}
#endif

	if (!baseUrl.empty()) {
		while (!baseUrl.empty() && std::isspace(static_cast<unsigned char>(baseUrl.front()))) {
			baseUrl.erase(baseUrl.begin());
		}
		while (!baseUrl.empty() &&
			   (std::isspace(static_cast<unsigned char>(baseUrl.back())) || baseUrl.back() == '/')) {
			baseUrl.pop_back();
		}
		if (!baseUrl.empty()) {
			RBX::Http::setTrustedBaseUrl(baseUrl);
		}
	}

	if (!contentFolder.empty()) {
		std::filesystem::path assetFolder = std::filesystem::path(directory) / contentFolder;
		RBX::ContentProvider::singleton().setAssetFolder(assetFolder.make_preferred().string().c_str());
	}

	CRenderSettings::singleton();
	RBX::DebugSettings::singleton();
	RBX::GameSettings::singleton();
	RBX::GlobalSettings::singleton()->loadState();
	logGlobalSettings();
}

void postMachineConfiguration(const std::string& baseUrl)
{
	if (baseUrl.empty()) {
		return;
	}

	std::string url(baseUrl + "/Game/MachineConfiguration.ashx");
	std::string response;

	try {
		std::stringstream stream;

		RBX::DebugSettings& debugSettings = RBX::DebugSettings::singleton();
		std::for_each(
			debugSettings.properties_begin(),
			debugSettings.properties_end(),
			[&stream](const RBX::Reflection::ConstProperty& property) { writeProperty("Profile", &stream, property); }
		);

		CRenderSettings& renderSettings = CRenderSettings::singleton();
		std::for_each(
			renderSettings.properties_begin(),
			renderSettings.properties_end(),
			[&stream](const RBX::Reflection::ConstProperty& property) { writeProperty("General", &stream, property); }
		);

		stream.flush();
		RBX::Http(url).post(stream, false, response);
	}
	catch (std::exception&) {
	}
}
