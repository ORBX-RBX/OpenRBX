#ifndef HTMLDIALOG_H
#define HTMLDIALOG_H

#include "HtmlView.h"

#include <memory>
#include <string>

class CRobloxDHtmlDialog : public CHtmlView
{
public:
	CRobloxDHtmlDialog(CRobloxApp& app, unsigned templateId, const std::string& url);

	void setExternal(std::shared_ptr<CExternal> external);
	bool createModal(RBX::Platform::Window& parent);

protected:
	std::shared_ptr<CExternal> OnGetExternal() override;

private:
	unsigned m_templateId;
	std::string m_url;
	std::shared_ptr<CExternal> m_external;
};

#endif // HTMLDIALOG_H
