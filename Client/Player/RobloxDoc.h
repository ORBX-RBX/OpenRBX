#ifndef ROBLOXDOC_H
#define ROBLOXDOC_H

#include "v8tree/Verb.h"

#include <memory>
#include <string>
#include <vector>

class CRobloxApp;
class CRobloxDoc;
class CWorkspace;

namespace RBX {
class DataModel;
class DocumentVerbs;
} // namespace RBX

class ReportAbuseVerb : public RBX::Verb
{
public:
	ReportAbuseVerb(RBX::VerbContainer* container, CRobloxDoc* document)
		: RBX::Verb(container, "ReportAbuse"), m_document(document)
	{
	}

	bool isEnabled() const override;
	void doIt(RBX::IDataState* dataState) override;

private:
	CRobloxDoc* m_document;
};

class ExitCommand : public RBX::Verb
{
public:
	ExitCommand(RBX::VerbContainer* container, CRobloxDoc* document)
		: RBX::Verb(container, "Exit"), m_document(document)
	{
	}

	void doIt(RBX::IDataState* dataState) override;

private:
	CRobloxDoc* m_document;
};

class CRobloxDoc
{
public:
	explicit CRobloxDoc(CRobloxApp& app);
	~CRobloxDoc();

	CRobloxApp& app() const { return m_app; }
	std::shared_ptr<RBX::DataModel> dataModel() const;
	const std::shared_ptr<CWorkspace>& workspace() const { return m_workspace; }
	const std::string& title() const { return m_title; }

	void deleteContents();
	bool newDocument();
	bool openDocument(const std::string& pathName);
	bool executeScriptFile(std::string fileName);
	void reportAbuse();

private:
	void createWorkspace();

	CRobloxApp& m_app;
	std::vector<std::unique_ptr<RBX::Verb>> m_ownedVerbs;
	std::unique_ptr<RBX::DocumentVerbs> m_commands;
	std::shared_ptr<CWorkspace> m_workspace;
	std::string m_title;
	bool m_openedLocalDocument = false;
};

#endif // ROBLOXDOC_H
