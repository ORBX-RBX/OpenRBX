#ifndef ROBLOXVIEW_H
#define ROBLOXVIEW_H

#include "RobloxWnd.h"
#include "UserInput.h"
#include "network/Players.h"
#include "network/SuperSafeChanged.h"
#include "util/Events.h"
#include "v8tree/Service.h"
#include "v8tree/Verb.h"

#include <memory>

class CMultiPlayerPane;
class CRobloxView;
class CWebToolbox;
class CWorkspace;
class CRobloxApp;

namespace RBX {
class DataModel;
}

class InsertModelFromRobloxVerb : public RBX::Verb
{
public:
	InsertModelFromRobloxVerb(CRobloxView* view, RBX::DataModel* dataModel);

	bool isEnabled() const override;
	bool isChecked() const override;
	void doIt(RBX::IDataState* dataState) override;

private:
	CRobloxView* m_view;
	RBX::DataModel* m_dataModel;
	double m_created;
};

class ToggleFullscreenVerb : public RBX::Verb
{
public:
	ToggleFullscreenVerb(RBX::VerbContainer* container, CRobloxApp* app)
		: RBX::Verb(container, "ToggleFullScreen"), m_app(app)
	{
	}

	bool isChecked() const override;
	void doIt(RBX::IDataState* dataState) override;

private:
	CRobloxApp* m_app;
};

class HelpCommand : public RBX::Verb
{
public:
	HelpCommand(RBX::VerbContainer* container, CRobloxView* view) : RBX::Verb(container, "Help"), m_view(view) {}

	void doIt(RBX::IDataState* dataState) override;

private:
	CRobloxView* m_view;
};

class CRobloxView : private CRobloxWnd::Host,
					private UserInput::Host,
					public RBX::Listener<RBX::ServiceProvider, RBX::ServiceAdded>,
					public RBX::Listener<RBX::ServiceProvider, RBX::ServiceRemoving>,
					public RBX::Listener<RBX::Network::Players, RBX::SuperSafeChanged>
{
public:
	explicit CRobloxView(CRobloxApp& app);
	~CRobloxView() override;

	bool create();
	void initialUpdate(std::shared_ptr<CWorkspace> workspace);
	void destroy();
	bool executeCommand(unsigned id);

	CRobloxWnd* window() const { return m_window.get(); }
	bool isToolboxVisible() const { return m_toolbox != nullptr; }
	void postCommand(unsigned id) override;
	void takeFocus() override;

protected:
	void onEvent(const RBX::ServiceProvider* source, RBX::ServiceAdded event) override;
	void onEvent(const RBX::ServiceProvider* source, RBX::ServiceRemoving event) override;
	void onEvent(const RBX::Network::Players* source, RBX::SuperSafeChanged event) override;

private:
	void attach(RBX::Platform::Window& window) override;
	void detach() override;
	void post(std::function<void()> function) override;
	bool isShown() const override;
	bool isAtScreenOrigin() const override;
	bool hasViewportFocus() const override;
	void focusChanged(bool focused) override;
	void requestClose() override;
	void warning(const std::string& title, const std::string& text) override;
	void quit() override;
	bool preTranslateEvent(const RBX::Platform::Event& event) override;

	bool isGameLayout() const override;
	std::shared_ptr<RBX::DataModel> activeDataModel() const override;
	std::vector<UserInput::Accelerator> accelerators() const override;

	int scaled(int size) const;
	bool chatHasFocus() const;
	void layoutChildren();
	void showHelp();
	void showToolbox(bool show);
	void updateMultiPlayerPane();
	void releaseDataModel();

	CRobloxApp& m_app;
	std::shared_ptr<bool> m_alive;
	std::unique_ptr<CRobloxWnd> m_window;
	std::shared_ptr<CWorkspace> m_workspace;
	std::shared_ptr<RBX::DataModel> m_dataModel;
	std::unique_ptr<CMultiPlayerPane> m_multiPlayerPane;
	std::unique_ptr<CWebToolbox> m_toolbox;
	std::unique_ptr<RBX::Verb> m_helpVerb;
	std::unique_ptr<RBX::Verb> m_toolboxVerb;
	std::unique_ptr<RBX::Verb> m_fullScreenVerb;
};

#endif // ROBLOXVIEW_H
