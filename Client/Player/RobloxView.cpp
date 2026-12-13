#include "RobloxView.h"

#include "BrowserView.h"
#include "ChatPrompt.h"
#include "CommandIds.h"
#include "MultiPlayerPane.h"
#include "Roblox.h"
#include "UserInputUtil.h"
#include "WebToolbox.h"
#include "Workspace.h"
#include "v8datamodel/DataModel.h"

#include <G3D/System.h>
#include <algorithm>
#include <cmath>

static const int toolboxWidth = 225;
static const int multiPlayerPaneHeight = 20;
static const int helpMargin = 12;
static const int helpMaximumHeight = 480;
static const double verbEnableDelay = 3.0;
static const int toolsCategory = 9;

InsertModelFromRobloxVerb::InsertModelFromRobloxVerb(CRobloxView* view, RBX::DataModel* dataModel)
	: RBX::Verb(dataModel, "ToggleToolbox"), m_view(view), m_dataModel(dataModel), m_created(G3D::System::getTick())
{
}

bool InsertModelFromRobloxVerb::isEnabled() const
{
	if (G3D::System::getTick() < m_created + verbEnableDelay) {
		return false;
	}
	return !RBX::Network::Players::clientIsPresent(m_dataModel, true);
}

bool InsertModelFromRobloxVerb::isChecked() const
{
	return m_view->isToolboxVisible();
}

void InsertModelFromRobloxVerb::doIt(RBX::IDataState* dataState)
{
	m_view->postCommand(ID_VIEW_TOOLBOX);
}

bool ToggleFullscreenVerb::isChecked() const
{
	return m_app->isFullScreen();
}

void ToggleFullscreenVerb::doIt(RBX::IDataState* dataState)
{
	m_app->postCommand(ID_VIEW_FULL_SCREEN);
}

void HelpCommand::doIt(RBX::IDataState* dataState)
{
	m_view->postCommand(ID_GAME_HELP);
}

CRobloxView::CRobloxView(CRobloxApp& app) : m_app(app), m_alive(std::make_shared<bool>(true))
{
}

CRobloxView::~CRobloxView()
{
	destroy();
}

bool CRobloxView::create()
{
	m_window.reset(new CRobloxWnd(false, *this, m_app.video(), *this));
	return m_window->create();
}

void CRobloxView::destroy()
{
	m_toolbox.reset();
	if (m_window) {
		m_window->setOverlay(nullptr);
	}
	m_multiPlayerPane.reset();
	releaseDataModel();
	if (m_window) {
		m_window->OnDestroy();
		m_window.reset();
	}
	m_dataModel.reset();
	m_workspace.reset();
}

bool CRobloxView::executeCommand(unsigned id)
{
	switch (id) {
	case ID_GAME_HELP:
		showHelp();
		return true;
	case ID_VIEW_TOOLBOX:
		showToolbox(m_toolbox == nullptr);
		return true;
	case ID_INSERT_TOOL:
		showToolbox(true);
		if (m_toolbox) {
			m_toolbox->showCategory(toolsCategory);
		}
		return true;
	default:
		return false;
	}
}

void CRobloxView::postCommand(unsigned id)
{
	m_app.postCommand(id);
}

int CRobloxView::scaled(int size) const
{
	return static_cast<int>(std::lround(size * m_window->window()->pixelDensity()));
}

void CRobloxView::layoutChildren()
{
	RBX::Platform::Window* window = m_window->window();
	int insetRight = m_toolbox ? scaled(toolboxWidth) : 0;
	int insetBottom = m_multiPlayerPane ? scaled(multiPlayerPaneHeight) : 0;

	m_window->setInsets(insetRight, insetBottom);
	if (m_toolbox) {
		m_toolbox->setBounds(m_window->viewWidth(), 0, insetRight, window->height());
	}
}

void CRobloxView::showHelp()
{
	const int margin = scaled(helpMargin);
	const int left = margin;
	const int top = margin;
	const int width = std::max(m_window->viewWidth() - 2 * margin, 0);
	const int height = std::max(m_window->viewHeight() - 2 * margin, 0);
	const int right = width / 2;
	const int bottom = std::min(scaled(helpMaximumHeight), height) - top;

	m_app.addFrame(
		CBrowserView::createPopup(
			m_app,
			*m_window->window(),
			left,
			top,
			std::max(right - left, 1),
			std::max(bottom - top, 1),
			m_app.baseUrl() + "/Game/Help.aspx"
		)
	);
}

void CRobloxView::showToolbox(bool show)
{
	bool shown = m_toolbox != nullptr;
	if (show == shown) {
		return;
	}

	if (show) {
		RBX::Platform::Window* window = m_window->window();
		int width = scaled(toolboxWidth);
		m_toolbox.reset(new CWebToolbox(m_app, *this, m_workspace));
		if (!m_toolbox->create(window->handle(), std::max(window->width() - width, 0), 0, width, window->height())) {
			m_toolbox.reset();
			return;
		}

		m_toolbox->initialUpdate();
	}
	else {
		m_toolbox.reset();
	}

	layoutChildren();
}

void CRobloxView::onEvent(const RBX::Network::Players* source, RBX::SuperSafeChanged event)
{
	m_app.post(m_alive, [this]() { updateMultiPlayerPane(); });
}

void CRobloxView::onEvent(const RBX::ServiceProvider* source, RBX::ServiceRemoving event)
{
	if (event.service->getClassName() == "NetworkClient") {
		m_app.post(m_alive, [this]() { showToolbox(false); });
	}

	if (event.service->getClassName() == "NetworkClient" || event.service->getClassName() == "Players") {
		m_app.post(m_alive, [this]() { updateMultiPlayerPane(); });
	}

	if (event.service->getClassName() == "Players") {
		static_cast<RBX::Network::Players*>(event.service.get())
			->RBX::Notifier<RBX::Network::Players, RBX::SuperSafeChanged>::removeListener(this);
	}
}

void CRobloxView::onEvent(const RBX::ServiceProvider* source, RBX::ServiceAdded event)
{
	if (event.service->getClassName() == "NetworkClient" || event.service->getClassName() == "Players") {
		m_app.post(m_alive, [this]() { updateMultiPlayerPane(); });
	}

	if (event.service->getClassName() == "Players") {
		static_cast<RBX::Network::Players*>(event.service.get())
			->RBX::Notifier<RBX::Network::Players, RBX::SuperSafeChanged>::addListener(this);
	}
}

void CRobloxView::updateMultiPlayerPane()
{
	if (!m_dataModel) {
		return;
	}

	bool showPane = false;
	{
		RBX::DataModel::Lock lock(m_dataModel);
		RBX::Network::Players* players = RBX::ServiceProvider::find<RBX::Network::Players>(m_dataModel.get());
		if (players) {
			if (RBX::Network::Players::clientIsPresent(m_dataModel.get(), true) && !players->superSafeOn()) {
				showPane = true;
			}
		}
	}

	bool paneShown = m_multiPlayerPane != nullptr;
	if (showPane != paneShown) {
		if (showPane) {
			m_multiPlayerPane.reset(new CMultiPlayerPane());
			m_multiPlayerPane->create(m_app, *m_window, m_dataModel.get());
			m_window->setOverlay(m_multiPlayerPane.get());
		}
		else {
			m_window->setOverlay(nullptr);
			m_multiPlayerPane.reset();
		}

		layoutChildren();
	}
}

void CRobloxView::releaseDataModel()
{
	if (!m_dataModel) {
		return;
	}

	RBX::DataModel::Lock lock(m_dataModel);
	m_helpVerb.reset();
	m_toolboxVerb.reset();
	m_fullScreenVerb.reset();
	RBX::stopListening<RBX::ServiceProvider, RBX::ServiceAdded>(m_dataModel, this);
	RBX::stopListening<RBX::ServiceProvider, RBX::ServiceRemoving>(m_dataModel, this);

	RBX::Network::Players* players = RBX::ServiceProvider::find<RBX::Network::Players>(m_dataModel.get());
	if (players) {
		players->RBX::Notifier<RBX::Network::Players, RBX::SuperSafeChanged>::removeListener(this);
	}
}

void CRobloxView::initialUpdate(std::shared_ptr<CWorkspace> workspace)
{
	releaseDataModel();
	m_window->setWorkspace(nullptr);
	m_dataModel.reset();

	m_workspace = std::move(workspace);
	m_window->setWorkspace(m_workspace.get());
	m_dataModel = m_workspace->dataModel();

	RBX::DataModel::Lock lock(m_dataModel);
	if (m_toolbox) {
		m_toolbox->setWorkspace(m_workspace);
	}
	RBX::startListening(m_dataModel, static_cast<RBX::Listener<RBX::ServiceProvider, RBX::ServiceAdded>*>(this));
	RBX::startListening(m_dataModel, static_cast<RBX::Listener<RBX::ServiceProvider, RBX::ServiceRemoving>*>(this));

	m_toolboxVerb.reset(new InsertModelFromRobloxVerb(this, m_dataModel.get()));
	m_helpVerb.reset(new HelpCommand(m_dataModel.get(), this));
	m_fullScreenVerb.reset(new ToggleFullscreenVerb(m_dataModel.get(), &m_app));

	m_window->buildGui();
}

void CRobloxView::attach(RBX::Platform::Window& window)
{
	m_app.attach(window);
}

void CRobloxView::detach()
{
}

void CRobloxView::post(std::function<void()> function)
{
	m_app.post(m_alive, std::move(function));
}

bool CRobloxView::isShown() const
{
	return m_window && m_window->window() && !m_window->window()->minimized();
}

bool CRobloxView::isAtScreenOrigin() const
{
	return m_window->window()->atScreenOrigin();
}

bool CRobloxView::chatHasFocus() const
{
	return m_multiPlayerPane && m_multiPlayerPane->chatPrompt()->hasFocus();
}

bool CRobloxView::hasViewportFocus() const
{
	return m_window->window()->focused() && !chatHasFocus();
}

void CRobloxView::takeFocus()
{
	if (chatHasFocus()) {
		m_multiPlayerPane->chatPrompt()->focusViewport();
	}
	else {
		m_window->raiseViewport();
	}
}

void CRobloxView::focusChanged(bool focused)
{
	if (chatHasFocus()) {
		return;
	}

	if (focused) {
		m_window->OnSetFocus();
	}
	else {
		m_window->OnKillFocus();
	}
}

void CRobloxView::requestClose()
{
	m_app.postCommand(ID_APP_EXIT);
}

void CRobloxView::warning(const std::string& title, const std::string& text)
{
	m_app.warning(title, text);
}

void CRobloxView::quit()
{
	m_app.quit();
}

bool CRobloxView::preTranslateEvent(const RBX::Platform::Event& event)
{
	if (event.type == RBX::Platform::Event::Type::Resized && m_window->window()) {
		layoutChildren();
	}
	return m_multiPlayerPane && m_multiPlayerPane->chatPrompt()->preTranslateEvent(event);
}

bool CRobloxView::isGameLayout() const
{
	return true;
}

std::shared_ptr<RBX::DataModel> CRobloxView::activeDataModel() const
{
	return m_dataModel;
}

std::vector<UserInput::Accelerator> CRobloxView::accelerators() const
{
	return {{VKEY_F1, ID_HELP, false, false, false}};
}
