#ifndef BROWSERVIEW_H
#define BROWSERVIEW_H

#include "HtmlView.h"

#include <memory>
#include <string>

class CBrowserView : public CHtmlView
{
public:
	explicit CBrowserView(CRobloxApp& app);

	static std::unique_ptr<CBrowserView> createPopup(
		CRobloxApp& app, RBX::Platform::Window& parent, int x, int y, int width, int height, const std::string& url
	);

protected:
	std::shared_ptr<CExternal> OnGetExternal() override;
	void OnBeforeNavigate2(const std::string& url, const std::string& targetFrameName, bool* cancel) override;

private:
	std::shared_ptr<CExternal> m_external;
};

#endif // BROWSERVIEW_H
