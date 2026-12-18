#include "RobloxDoc.h"

#include "CommandIds.h"
#include "HtmlDialog.h"
#include "Roblox.h"
#include "Workspace.h"
#include "network/Players.h"
#include "script/ScriptContext.h"
#include "security/SecurityContext.h"
#include "util/ContentProvider.h"
#include "util/Http.h"
#include "util/standardout.h"
#include "v8datamodel/Commands.h"
#include "v8datamodel/DataModel.h"
#include "v8datamodel/DocumentVerbs.h"

#include <algorithm>
#include <cctype>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <string_view>

#ifdef _WIN32
#include <cstring>
#include <shlobj.h>
#include <shlwapi.h>
#include <windows.h>
#endif

static const unsigned reportAbuseTemplateId = 123;

// Studio's Test Solo/Server launches the Player with a local test copy (Visit.rbxl
// / Server.rbxl) and a -script pointing at visit.ashx / gameserver.ashx. Older
// portals prepend a game:Load(...) that would replace the local test map with a
// remote place (place 1), so drop that leading load when a local file was opened.
static bool isStudioTestScript(const std::string& fileName)
{
	std::string path = fileName;
	std::size_t query = path.find_first_of("?#");
	if (query != std::string::npos) {
		path.erase(query);
	}
	std::size_t slash = path.find_last_of("/\\");
	std::string name = slash == std::string::npos ? path : path.substr(slash + 1);
	std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) {
		return static_cast<char>(std::tolower(c));
	});
	return name == "visit.ashx" || name == "gameserver.ashx";
}

static void stripLeadingPlaceLoad(std::string& script)
{
	std::size_t pos = 0;
	while (pos < script.size()) {
		std::size_t lineEnd = script.find('\n', pos);
		if (lineEnd == std::string::npos) {
			lineEnd = script.size();
		}
		std::string_view line(script.data() + pos, lineEnd - pos);
		std::size_t first = line.find_first_not_of(" \t\r");
		if (first == std::string_view::npos) {
			pos = lineEnd + 1;
			continue;
		}
		if (line.substr(first).starts_with("game:Load(")) {
			script.erase(pos, lineEnd < script.size() ? lineEnd - pos + 1 : lineEnd - pos);
		}
		return;
	}
}

bool ReportAbuseVerb::isEnabled() const
{
	RBX::DataModel::Lock lock(m_document->dataModel());
	return m_document->dataModel()->create<RBX::Network::Players>()->canReportAbuse();
}

void ReportAbuseVerb::doIt(RBX::IDataState* dataState)
{
	m_document->app().postCommand(ID_TOOLS_REPORT_ABUSE);
}

void ExitCommand::doIt(RBX::IDataState* dataState)
{
	m_document->app().postCommand(ID_APP_EXIT);
}

CRobloxDoc::CRobloxDoc(CRobloxApp& app) : m_app(app)
{
}

CRobloxDoc::~CRobloxDoc() = default;

std::shared_ptr<RBX::DataModel> CRobloxDoc::dataModel() const
{
	if (m_workspace) {
		return m_workspace->dataModel();
	}

	return std::shared_ptr<RBX::DataModel>();
}

void CRobloxDoc::createWorkspace()
{
	m_workspace = std::make_shared<CWorkspace>();

	std::shared_ptr<RBX::DataModel> dataModel = m_workspace->dataModel();
	RBX::DataModel::Lock lock(dataModel);

	dataModel->setName(m_title);

	m_commands.reset(new RBX::DocumentVerbs(dataModel.get()));

	RBX::Workspace* workspace = m_workspace->workspace();
	m_ownedVerbs.emplace_back(new ReportAbuseVerb(dataModel.get(), this));
	m_ownedVerbs.emplace_back(new ExitCommand(dataModel.get(), this));
	m_ownedVerbs.emplace_back(new RBX::FixedCameraCommand(workspace));
	m_ownedVerbs.emplace_back(new RBX::CameraPanLeftCommand(workspace));
	m_ownedVerbs.emplace_back(new RBX::CameraPanRightCommand(workspace));
	m_ownedVerbs.emplace_back(new RBX::CameraTiltUpCommand(workspace));
	m_ownedVerbs.emplace_back(new RBX::CameraTiltDownCommand(workspace));
	m_ownedVerbs.emplace_back(new RBX::CameraZoomInCommand(workspace));
	m_ownedVerbs.emplace_back(new RBX::CameraZoomOutCommand(workspace));
	m_ownedVerbs.emplace_back(new RBX::CameraCenterCommand(workspace));
	m_ownedVerbs.emplace_back(new RBX::CameraZoomExtentsCommand(workspace));
	m_ownedVerbs.emplace_back(new RBX::CameraModelViewCommand(workspace));
}

bool CRobloxDoc::newDocument()
{
	deleteContents();
	m_openedLocalDocument = false;
	m_title = "Place1";

	try {
		createWorkspace();
	}
	catch (std::exception& e) {
		RBX::StandardOut::singleton()->print(RBX::MESSAGE_ERROR, e);
		m_app.warning(m_app.appName(), "An error occured while creating the document");
		return false;
	}

	return true;
}

bool CRobloxDoc::openDocument(const std::string& pathName)
{
	std::filesystem::path path = std::filesystem::absolute(pathName).lexically_normal();

#ifdef _WIN32
	char cachePath[MAX_PATH];
	if (SHGetFolderPathA(nullptr, CSIDL_INTERNET_CACHE, nullptr, 0, cachePath) == S_OK) {
		char relativePath[MAX_PATH];
		if (PathRelativePathToA(relativePath, cachePath, FILE_ATTRIBUTE_DIRECTORY, path.string().c_str(), 0) &&
			std::strncmp(relativePath, ".\\", 2) == 0) {
			return false;
		}
	}
#endif

	deleteContents();
	m_title = path.filename().string();
	createWorkspace();

	try {
		std::unique_ptr<std::istream> stream = RBX::ContentProvider::singleton().getContent(
			RBX::ContentId::fromFile(path.make_preferred().string().c_str())
		);
		m_workspace->load(*stream);
	}
	catch (std::exception& e) {
		RBX::StandardOut::singleton()->print(RBX::MESSAGE_ERROR, e);
		m_app.warning(m_app.appName(), "Unable to open document " + pathName + ".\n" + e.what());
		return false;
	}

	m_openedLocalDocument = true;
	return true;
}

bool CRobloxDoc::executeScriptFile(std::string fileName)
{
	std::string script;
	if (RBX::ContentProvider::isHttpUrl(fileName.c_str())) {
		RBX::Http(fileName).get(script);
	}
	else {
		std::ifstream file(fileName, std::ios::binary);
		if (!file) {
			throw std::runtime_error("Unable to open " + fileName);
		}
		script.assign(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
	}

	if (m_openedLocalDocument && isStudioTestScript(fileName)) {
		stripLeadingPlaceLoad(script);
	}

	std::shared_ptr<RBX::DataModel> dataModel = m_workspace->dataModel();
	RBX::DataModel::Lock lock(dataModel);
	std::vector<RBX::Reflection::Value> arguments;
	try {
		dataModel->create<RBX::ScriptContext>()->executeInNewThread(
			RBX::Security::LocalGUI, script.c_str(), fileName.c_str(), arguments
		);
		return true;
	}
	catch (std::exception&) {
		return false;
	}
}

void CRobloxDoc::deleteContents()
{
	if (!m_workspace) {
		return;
	}

	{
		RBX::DataModel::Lock lock(m_workspace->dataModel());
		m_ownedVerbs.clear();
		m_commands.reset();
	}

	m_workspace->closeDataModel();
	m_workspace.reset();
}

void CRobloxDoc::reportAbuse()
{
	std::unique_ptr<CRobloxDHtmlDialog> dialog(
		new CRobloxDHtmlDialog(m_app, reportAbuseTemplateId, m_app.baseUrl() + "/AbuseReport/InGameChat.aspx")
	);
	dialog->setExternal(std::make_shared<CWorkspaceExternal>(m_workspace));
	if (dialog->createModal(m_app.mainWindow())) {
		m_app.addFrame(std::move(dialog));
	}
}
