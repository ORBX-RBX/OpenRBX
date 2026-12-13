#ifndef HTMLVIEW_H
#define HTMLVIEW_H

#include "DocView.h"
#include "WebBrowser.h"

#include <QString>

class CHtmlView : public View, protected WebBrowser::Host
{
public:
	explicit CHtmlView(QWidget* parent = nullptr);
	~CHtmlView() override;

	bool create() override;

	static QString quoteScriptString(const QString& text);

	void Navigate(const QString& url, const QString& targetFrameName = QString());
	void LoadFromResource(unsigned id);
	void ExecuteScript(const QString& script);
	void SetScriptsEnabled(bool enabled);
	void InstallBridge();
	void GoBack();
	void GoForward();
	void Refresh();
	void Stop();
	bool GetBusy() const { return m_browser.busy(); }
	QString GetLocationURL() const { return QString::fromStdString(m_browser.locationUrl()); }

	QWidget* GetBrowserWindow() const { return m_host; }
	void SetBrowserGeometry(const QRect& rect);
	void ResetExternal();

protected:
	void post(std::function<void()> function) override;

	void resizeEvent(QResizeEvent* event) override;
#ifndef _WIN32
	bool eventFilter(QObject* watched, QEvent* event) override;
#endif

private:
	QWidget* m_host;
	WebBrowser m_browser;
	bool m_customGeometry;
};

#endif // HTMLVIEW_H
