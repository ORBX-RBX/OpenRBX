#ifndef WEBTOOLBOX_H
#define WEBTOOLBOX_H

#include "HtmlView.h"

#include <memory>

class CRobloxView;
class CWorkspace;

class CWebToolbox : public CHtmlView
{
public:
	CWebToolbox(CRobloxApp& app, CRobloxView& view, std::shared_ptr<CWorkspace> workspace);

	void initialUpdate();
	void showCategory(int category);
	void setWorkspace(std::shared_ptr<CWorkspace> workspace);

protected:
	std::shared_ptr<CExternal> OnGetExternal() override;
	void OnBrowserFocus() override;

private:
	void focusViewport();

	CRobloxView& m_view;
	std::shared_ptr<CWorkspace> m_workspace;
};

#endif // WEBTOOLBOX_H
