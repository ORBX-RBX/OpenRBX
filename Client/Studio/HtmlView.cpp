#include "HtmlView.h"

#include "Resources.h"

#include <QFile>
#include <QResizeEvent>

#ifndef _WIN32
#include <QAbstractNativeEventFilter>
#include <QApplication>
#include <QPlatformSurfaceEvent>
#include <QWindow>
#include <xcb/xcb.h>

class XEmbedFilter : public QAbstractNativeEventFilter
{
public:
	bool nativeEventFilter(const QByteArray& eventType, void* message, qintptr* result) override
	{
		xcb_generic_event_t* event = static_cast<xcb_generic_event_t*>(message);
		unsigned type = event->response_type & ~0x80;
		if (type == XCB_CLIENT_MESSAGE) {
			xcb_client_message_event_t* client = reinterpret_cast<xcb_client_message_event_t*>(event);
			if (!WebBrowser::requestsFocus(client->type, client->data.data32[1])) {
				return false;
			}

			WebBrowser* browser = WebBrowser::findByParent(client->window);
			if (browser) {
				if (QWidget* host = QWidget::find(client->window)) {
					host->setFocus(Qt::MouseFocusReason);
				}
				browser->focusRequested();
			}
			return browser != nullptr;
		}

		if (type == XCB_KEY_PRESS || type == XCB_KEY_RELEASE) {
			WebBrowser* browser = WebBrowser::findByFocus();
			if (browser) {
				const xcb_key_press_event_t* key = reinterpret_cast<xcb_key_press_event_t*>(event);
				browser->forwardKey(
					type == XCB_KEY_PRESS,
					key->detail,
					key->state,
					key->time,
					key->root,
					key->event_x,
					key->event_y,
					key->root_x,
					key->root_y
				);
			}
			return browser != nullptr;
		}
		return false;
	}
};
#endif

QString CHtmlView::quoteScriptString(const QString& text)
{
	return QString::fromStdString(WebBrowser::quoteScriptString(text.toStdString()));
}

CHtmlView::CHtmlView(QWidget* parent)
	: View(parent), m_host(new QWidget(this)), m_browser(*this), m_customGeometry(false)
{
	m_host->setAttribute(Qt::WA_NativeWindow);
	m_host->setBackgroundRole(QPalette::Base);
	m_host->setAutoFillBackground(true);
}

CHtmlView::~CHtmlView()
{
	m_browser.destroy();
}

#ifndef _WIN32
bool CHtmlView::eventFilter(QObject* watched, QEvent* event)
{
	if (event->type() == QEvent::PlatformSurface && watched == m_host->windowHandle() &&
		static_cast<QPlatformSurfaceEvent*>(event)->surfaceEventType() ==
			QPlatformSurfaceEvent::SurfaceAboutToBeDestroyed) {
		m_browser.destroy();
	}
	return View::eventFilter(watched, event);
}
#endif

void CHtmlView::SetBrowserGeometry(const QRect& rect)
{
	m_customGeometry = true;
	m_host->setGeometry(rect);
	m_browser.setBounds(0, 0, rect.width(), rect.height());
}

void CHtmlView::resizeEvent(QResizeEvent* event)
{
	View::resizeEvent(event);
	if (!m_customGeometry) {
		m_host->setGeometry(rect());
		m_browser.setBounds(0, 0, width(), height());
	}
}

void CHtmlView::post(std::function<void()> function)
{
	QMetaObject::invokeMethod(this, std::move(function), Qt::QueuedConnection);
}

void CHtmlView::SetScriptsEnabled(bool enabled)
{
	m_browser.setScriptsEnabled(enabled);
}

void CHtmlView::InstallBridge()
{
	m_browser.installBridge();
}

void CHtmlView::ResetExternal()
{
	m_browser.resetExternal();
}

bool CHtmlView::create()
{
	int width = m_host->width();
	int height = m_host->height();
	if (!m_browser.create(m_host->winId(), 0, 0, width, height)) {
		return false;
	}

#ifndef _WIN32
	static XEmbedFilter filter;
	static bool filterInstalled = false;
	if (!filterInstalled) {
		QCoreApplication::instance()->installNativeEventFilter(&filter);
		filterInstalled = true;
	}

	m_host->windowHandle()->installEventFilter(this);
	QObject::connect(qApp, &QApplication::focusChanged, this, [this](QWidget* old, QWidget* now) {
		if (now == m_host) {
			m_browser.setFocused(true);
		}
		else if (old == m_host) {
			m_browser.setFocused(false);
		}
	});
	QObject::connect(qApp, &QGuiApplication::focusWindowChanged, this, [this](QWindow* window) {
		bool active = window && window == m_host->window()->windowHandle();
		m_browser.activate(active);
	});
	if (m_host->window()->isActiveWindow()) {
		m_browser.activate(true);
	}
#endif
	return true;
}

void CHtmlView::Navigate(const QString& url, const QString& targetFrameName)
{
	m_browser.navigate(url.toStdString(), targetFrameName.toStdString());
}

void CHtmlView::LoadFromResource(unsigned id)
{
	QFile file(Resources::htmlPath(id));
	if (!file.open(QIODevice::ReadOnly)) {
		return;
	}

	m_browser.setHtml(QString::fromLatin1(file.readAll()).toStdString());
}

void CHtmlView::ExecuteScript(const QString& script)
{
	m_browser.executeScript(script.toStdString());
}

void CHtmlView::GoBack()
{
	m_browser.goBack();
}

void CHtmlView::GoForward()
{
	m_browser.goForward();
}

void CHtmlView::Refresh()
{
	m_browser.refresh();
}

void CHtmlView::Stop()
{
	m_browser.stop();
}
