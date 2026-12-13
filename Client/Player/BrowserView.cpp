#include "BrowserView.h"

#include "BrowserViewExternal.h"
#include "Roblox.h"
#include "util/Http.h"

#include <algorithm>

CBrowserView::CBrowserView(CRobloxApp& app) : CHtmlView(app)
{
}

std::unique_ptr<CBrowserView> CBrowserView::createPopup(
	CRobloxApp& app, RBX::Platform::Window& parent, int x, int y, int width, int height, const std::string& url
)
{
	std::unique_ptr<CBrowserView> view(new CBrowserView(app));

	const float density = parent.pixelDensity();
	int parentX = 0;
	int parentY = 0;
	parent.position(parentX, parentY);
	const int frameX = parentX + static_cast<int>(x / density);
	const int frameY = parentY + static_cast<int>(y / density);
	const int frameWidth = static_cast<int>(width / density);
	const int frameHeight = static_cast<int>(height / density);
	if (!view->createFrame(RBX::Platform::WindowStyle::Utility, parent, frameX, frameY, frameWidth, frameHeight)) {
		return view;
	}
	view->Navigate(url);

	int top = 0;
	int left = 0;
	int bottom = 0;
	int right = 0;
	RBX::Platform::Window* frame = view->frame();
	if (frame->bordersSize(top, left, bottom, right)) {
		frame->setSize(std::max(frameWidth - left - right, 1), std::max(frameHeight - top - bottom, 1));
		frame->setPosition(frameX + left, frameY + top);
	}
	return view;
}

std::shared_ptr<CExternal> CBrowserView::OnGetExternal()
{
	if (!m_external) {
		m_external = std::make_shared<CBrowserViewExternal>(m_app, false);
	}

	return m_external;
}

void CBrowserView::OnBeforeNavigate2(const std::string& url, const std::string& targetFrameName, bool* cancel)
{
	CHtmlView::OnBeforeNavigate2(url, targetFrameName, cancel);
	if (*cancel) {
		return;
	}

	if (targetFrameName.empty() && url != "about:blank" && !RBX::Http::isScript(url.c_str()) &&
		!RBX::Http::isRobloxSite(url.c_str())) {
		m_browser.navigate(url, "_blank");
		*cancel = true;
	}
}
