#include "Workspace.h"

#include "Content.h"
#include "script/ScriptContext.h"
#include "security/SecurityContext.h"
#include "util/Http.h"
#include "util/Utilities.h"
#include "util/standardout.h"
#include "v8datamodel/Accoutrement.h"
#include "v8datamodel/Commands.h"
#include "v8xml/SerializerV2.h"
#include "v8xml/XmlSerializer.h"

#include <G3D/format.h>
#include <algorithm>
#include <fstream>

CWorkspace::CWorkspace()
{
	m_dataModel = RBX::DataModel::createDataModel();

	RBX::DataModel::Lock lock(m_dataModel);
	m_runService = RBX::shared_from(m_dataModel->create<RBX::RunService>());
	RBX::startListening<RBX::Workspace, RBX::DrawChanged>(m_dataModel->getWorkspace(), this);
	RBX::startListening<RBX::Selection, RBX::SelectionChanged>(m_dataModel->create<RBX::Selection>(), this);
}

CWorkspace::~CWorkspace()
{
	closeDataModel();
}

std::shared_ptr<RBX::DataModel> CWorkspace::dataModel() const
{
	return m_dataModel;
}

RBX::Workspace* CWorkspace::workspace() const
{
	return m_dataModel ? m_dataModel->getWorkspace() : nullptr;
}

void CWorkspace::onEvent(const RBX::Workspace* source, RBX::DrawChanged event)
{
	m_runService->invalidateRunViews();
}

void CWorkspace::onEvent(const RBX::Selection* source, RBX::SelectionChanged event)
{
	m_runService->invalidateRunViews();
}

void CWorkspace::load(std::istream& stream)
{
	RBX::DataModel::Lock lock(m_dataModel);
	SerializerV2 serializer;
	serializer.load(stream, m_dataModel.get());
	workspace()->joinAllHack();
	workspace()->raiseDrawChanged();
}

std::unique_ptr<XmlElement> CWorkspace::writeDocument()
{
	std::unique_ptr<XmlElement> root(SerializerV2::newRootElement());
	RBX::DataModel::Lock lock(m_dataModel);
	dataModel()->writeChildren(root.get());
	return root;
}

void CWorkspace::closeDataModel()
{
	if (m_dataModel) {
		{
			RBX::DataModel::Lock lock(m_dataModel);
			RBX::stopListening<RBX::Selection, RBX::SelectionChanged>(m_dataModel->find<RBX::Selection>(), this);
			RBX::stopListening<RBX::Workspace, RBX::DrawChanged>(m_dataModel->getWorkspace(), this);
		}

		m_runService.reset();
		RBX::DataModel::closeDataModel(m_dataModel, true);
		m_dataModel.reset();
	}
}

std::unique_ptr<std::vector<RBX::Reflection::Value>> CWorkspace::DoExecScript(
	const char* script, const std::vector<RBX::Reflection::Value>& arguments
)
{
	try {
		RBX::DataModel::Lock lock(m_dataModel);
		return dataModel()->create<RBX::ScriptContext>()->executeInNewThread(
			RBX::Security::TrustedCOM, script, nullptr, arguments
		);
	}
	catch (std::exception& e) {
		std::string text(script);
		std::string message = G3D::format("DoExecScript failed because %s.  %s", e.what(), text.substr(0, 64).c_str());
		RBX::StandardOut::singleton()->print(RBX::MESSAGE_ERROR, "%s", message.c_str());
		throw std::runtime_error(message);
	}
}

std::unique_ptr<std::vector<RBX::Reflection::Value>> CWorkspace::ExecUrlScript(
	const std::string& url, const std::vector<RBX::Reflection::Value>& arguments
)
{
	// Remember placeId when opening a place for editing (e.g. /Game/Edit.ashx?placeId=123)
	{
		std::string lower = url;
		std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char c) {
			return static_cast<char>(std::tolower(c));
		});
		const std::size_t pos = lower.find("placeid=");
		if (pos != std::string::npos) {
			std::size_t p = pos + 8;
			int parsed = 0;
			bool hasDigits = false;
			while (p < lower.size() && std::isdigit(static_cast<unsigned char>(lower[p]))) {
				parsed = parsed * 10 + (lower[p] - '0');
				hasDigits = true;
				++p;
			}
			if (hasDigits && parsed > 0) {
				m_placeId = parsed;
			}
		}
	}

	std::string script;

	try {
		std::unique_ptr<std::istream> content = RBX::ContentProvider::singleton().getContent(RBX::ContentId(url));
		script = RBX::readStream(*content);
	}
	catch (std::exception& e) {
		std::string message = G3D::format("Failed to get URL, %s", e.what());
		RBX::StandardOut::singleton()->print(RBX::MESSAGE_ERROR, "%s", message.c_str());
		throw std::runtime_error(message);
	}

	auto result = DoExecScript(script.c_str(), arguments);
	if (m_dataModel && workspace()) {
		RBX::DataModel::Lock lock(m_dataModel);
		workspace()->raiseDrawChanged();
	}
	if (m_runService) {
		m_runService->invalidateRunViews();
	}
	return result;
}

void CWorkspace::Close()
{
	closeDataModel();
}

std::unique_ptr<XmlElement> CWorkspace::writeSelectionElement()
{
	std::unique_ptr<XmlElement> root(SerializerV2::newRootElement());
	RBX::DataModel::Lock lock(m_dataModel);
	const bool prevUnlocked = RBX::Accoutrement::writeUnlocked;
	RBX::Accoutrement::writeUnlocked = true;
	struct UnlockGuard
	{
		bool prev;
		~UnlockGuard() { RBX::Accoutrement::writeUnlocked = prev; }
	} unlockGuard{prevUnlocked};
	RBX::Selection* selection = RBX::ServiceProvider::create<RBX::Selection>(workspace());
	std::for_each(
		selection->begin(), selection->end(), [container = root.get()](const std::shared_ptr<RBX::Instance>& instance) {
			RBX::appendInstanceXml(container, instance);
		}
	);
	return root;
}

void CWorkspace::serialize(const XmlElement* root, std::ostream* stream)
{
	TextXmlWriterWithEmbeddedContent writer(*stream);
	writer.serialize(root);
}

bool CWorkspace::SaveSelectionToFile(const std::string& pathName)
{
	std::ofstream stream;
	stream.open(pathName.c_str(), std::ios_base::out);

	RBX::DataModel::Lock lock(m_dataModel);
	serialize(writeSelectionElement().get(), &stream);
	return true;
}

void CWorkspace::insertContent(RBX::ContentId contentId, bool intoSelection)
{
	if (m_dataModel->findFirstChildByName("NetworkClient")) {
		return;
	}

	RBX::DataModel::Lock lock(m_dataModel);
	RBX::Selection* selection = RBX::ServiceProvider::create<RBX::Selection>(workspace());
	RBX::Instance* parent = intoSelection && selection->size() == 1 ? selection->front().get() : workspace();
	RBX::InsertMode insertMode = intoSelection ? RBX::INSERT_TO_TREE : RBX::INSERT_TO_3D_VIEW;
	RBX::PromptMode promptMode = intoSelection ? RBX::SUPPRESS_PROMPTS : RBX::ALLOW_PROMPTS;
	std::vector<std::shared_ptr<RBX::Instance>> instances;

	try {
		{
			std::unique_ptr<std::istream> stream = RBX::ContentProvider::singleton().getContent(contentId);
			TextXmlParser machine(stream->rdbuf());
			std::unique_ptr<XmlElement> root = machine.parse();
			SerializerV2().loadInstances(root.get(), instances);
		}

		workspace()->insertInstances(instances, parent, insertMode, promptMode);

		if (m_runService->getRunState() == RBX::RS_NORMAL) {
			const std::vector<std::shared_ptr<RBX::Instance>>& items = instances;
			selection->setSelection(items.begin(), items.end());
		}
	}
	catch (...) {
		std::for_each(instances.begin(), instances.end(), [](const std::shared_ptr<RBX::Instance>& instance) {
			instance->setParent(nullptr);
		});
		throw;
	}
}

std::unique_ptr<std::vector<RBX::Reflection::Value>> CWorkspace::ExecScript(
	const std::string& script, const std::vector<RBX::Reflection::Value>& arguments
)
{
	if (RBX::ContentProvider::isHttpUrl(script)) {
		return ExecUrlScript(script, arguments);
	}

	auto result = DoExecScript(script.c_str(), arguments);
	if (m_dataModel && workspace()) {
		RBX::DataModel::Lock lock(m_dataModel);
		workspace()->raiseDrawChanged();
	}
	if (m_runService) {
		m_runService->invalidateRunViews();
	}
	return result;
}

void CWorkspace::Write(std::ostream& stream)
{
	serialize(writeDocument().get(), &stream);
}

void CWorkspace::WriteSelection(std::ostream& stream)
{
	serialize(writeSelectionElement().get(), &stream);
}

bool CWorkspace::SaveToFile(const std::string& pathName)
{
	try {
		std::ofstream stream;
		stream.open(pathName.c_str(), std::ios_base::out | std::ios_base::binary);

		RBX::DataModel::Lock lock(m_dataModel);
		serialize(writeDocument().get(), &stream);
		return true;
	}
	catch (const std::exception& e) {
		RBX::StandardOut::singleton()->print(RBX::MESSAGE_ERROR, "%s", e.what());
		return false;
	}
}

bool CWorkspace::Insert(const std::string& url)
{
	try {
		insertContent(RBX::ContentId(url), false);
		return true;
	}
	catch (const std::exception& e) {
		RBX::StandardOut::singleton()->print(RBX::MESSAGE_ERROR, "%s", e.what());
		return false;
	}
}

CWorkspaceExternal::CWorkspaceExternal(std::shared_ptr<CWorkspace> workspace) : m_workspace(std::move(workspace))
{
}

std::map<std::string, CExternal::MemberKind> CWorkspaceExternal::GetMembers() const
{
	return {
		{"Insert", Method},
		{"Write", Method},
		{"WriteSelection", Method},
		{"ExecScript", Method},
		{"ExecUrlScript", Method},
		{"Close", Method},
	};
}

nlohmann::json CWorkspaceExternal::Call(
	const std::string& name, const nlohmann::json& args, const std::string& siteUrl, CExternalObjects& objects
)
{
	if (name == "Close") {
		m_workspace->Close();
		return nullptr;
	}

	checkSiteTrust(siteUrl);

	if (!m_workspace->dataModel()) {
		throw comError("Workspace is closed");
	}

	if (name == "Insert") {
		std::string url = stringArgument(args, 0);
		if (!RBX::Http::trustCheck(url.c_str())) {
			throw comError(G3D::format("Untrusted Url: %s", url.c_str()));
		}

		try {
			m_workspace->insertContent(RBX::ContentId(url), false);
		}
		catch (const std::exception& e) {
			throw comError(e.what());
		}
		return nullptr;
	}
	if (name == "Write" || name == "WriteSelection") {
		try {
			std::shared_ptr<CContent> content = std::make_shared<CContent>();
			if (name == "Write") {
				m_workspace->Write(content->m_stream);
			}
			else {
				m_workspace->WriteSelection(content->m_stream);
			}
			return objects.Wrap(content);
		}
		catch (const std::exception& e) {
			throw comError(e.what());
		}
	}
	if (name == "ExecScript" || name == "ExecUrlScript") {
		std::string script = stringArgument(args, 0);
		std::vector<RBX::Reflection::Value> values = arguments(args, 1);
		std::unique_ptr<std::vector<RBX::Reflection::Value>> results =
			name == "ExecScript" ? m_workspace->ExecScript(script, values) : m_workspace->ExecUrlScript(script, values);
		return toSafeArray(*results);
	}
	return CExternal::Call(name, args, siteUrl, objects);
}
