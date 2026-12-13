#include "WebToolbox.h"

#include "Roblox.h"
#include "RobloxView.h"
#include "Workspace.h"

#include <string>

CWebToolbox::CWebToolbox(CRobloxApp& app, CRobloxView& view, std::shared_ptr<CWorkspace> workspace)
	: CHtmlView(app), m_view(view), m_workspace(std::move(workspace))
{
}

void CWebToolbox::focusViewport()
{
	m_view.takeFocus();
}

void CWebToolbox::showCategory(int category)
{
	Navigate(m_app.baseUrl() + "/IDE/ClientToolbox.aspx?Category=" + std::to_string(category));
}

void CWebToolbox::setWorkspace(std::shared_ptr<CWorkspace> workspace)
{
	m_workspace = std::move(workspace);
	m_browser.resetExternal();
}

void CWebToolbox::initialUpdate()
{
	Navigate(m_app.baseUrl() + "/IDE/ClientToolbox.aspx");
}

std::shared_ptr<CExternal> CWebToolbox::OnGetExternal()
{
	focusViewport();
	return std::make_shared<CWorkspaceExternal>(m_workspace);
}

void CWebToolbox::OnBrowserFocus()
{
	focusViewport();
}
