#include "RobloxWndHost.h"

#include "ActiveDocView.h"
#include "MainFrm.h"
#include "Resources.h"
#include "Roblox.h"
#include "SystemMessageBox.h"

#include <QApplication>
#include <QFocusEvent>
#include <QPointer>
#include <QResizeEvent>
#include <QTimer>
#include <QWindow>
#include <algorithm>

class ViewportBridge : public QWindow
{
public:
	explicit ViewportBridge(QWindow* viewport) : m_viewport(viewport) { viewport->setParent(this); }

protected:
	void resizeEvent(QResizeEvent* event) override
	{
		if (m_viewport) {
			m_viewport->setGeometry(QRect(QPoint(0, 0), event->size()));
		}
	}

private:
	QPointer<QWindow> m_viewport;
};

RobloxWndHost::RobloxWndHost(bool alpha, QWidget* parent)
	: QWidget(parent), m_foreign(nullptr), m_container(nullptr), m_wnd(alpha, *this, theApp.video(), *this)
{
	setFocusPolicy(Qt::StrongFocus);
	resize(std::max(width(), 100), std::max(height(), 100));
}

RobloxWndHost::~RobloxWndHost()
{
	m_wnd.OnDestroy();
}

bool RobloxWndHost::create()
{
	if (!m_wnd.create()) {
		return false;
	}

	QTimer* timer = new QTimer(this);
	connect(timer, &QTimer::timeout, this, [this]() { m_wnd.OnTimer(); });
	timer->start(200);
	return true;
}

void RobloxWndHost::takeFocus()
{
	if (!m_container) {
		return;
	}

	if (m_container->hasFocus()) {
		m_wnd.raiseViewport();
	}
	else {
		m_container->setFocus(Qt::MouseFocusReason);
	}
}

bool RobloxWndHost::eventFilter(QObject* watched, QEvent* event)
{
	if (watched == m_container && m_wnd.window()) {
		if (event->type() == QEvent::FocusIn) {
			m_wnd.OnSetFocus();
			return true;
		}
		if (event->type() == QEvent::FocusOut) {
			if (static_cast<QFocusEvent*>(event)->reason() == Qt::PopupFocusReason) {
				m_wnd.window()->setFocusable(false);
			}
			m_wnd.OnKillFocus();
		}
	}

	return QWidget::eventFilter(watched, event);
}

void RobloxWndHost::onFocusChanged(QWidget* now)
{
	if (m_wnd.window() && now && now != m_container && now->window() == m_container->window()) {
		m_wnd.window()->setFocusable(false);
	}
}

void RobloxWndHost::resizeEvent(QResizeEvent* event)
{
	QWidget::resizeEvent(event);
	if (m_container) {
		m_container->setGeometry(rect());
	}
}

void RobloxWndHost::attach(RBX::Platform::Window& window)
{
	m_foreign = QWindow::fromWinId(static_cast<WId>(window.handle()));

	m_container = QWidget::createWindowContainer(new ViewportBridge(m_foreign), this);
	m_container->setFocusPolicy(Qt::StrongFocus);
	m_container->installEventFilter(this);
	m_container->setGeometry(rect());
	m_container->show();
	setFocusProxy(m_container);

	m_foreign->setGeometry(QRect(QPoint(0, 0), size()));
	m_foreign->show();
	window.show();
	window.setFocusable(m_container->hasFocus());

	connect(qApp, &QApplication::focusChanged, this, [this](QWidget*, QWidget* now) { onFocusChanged(now); });
}

void RobloxWndHost::detach()
{
	delete m_foreign;
	m_foreign = nullptr;
}

void RobloxWndHost::post(std::function<void()> function)
{
	QMetaObject::invokeMethod(this, std::move(function), Qt::QueuedConnection);
}

bool RobloxWndHost::isShown() const
{
	return isVisible() && !window()->isMinimized();
}

bool RobloxWndHost::isAtScreenOrigin() const
{
	return m_container->mapToGlobal(QPoint(0, 0)) == QPoint(0, 0);
}

bool RobloxWndHost::hasViewportFocus() const
{
	return m_container->hasFocus();
}

void RobloxWndHost::requestClose()
{
	QMetaObject::invokeMethod(window(), &QWidget::close, Qt::QueuedConnection);
}

void RobloxWndHost::warning(const std::string& title, const std::string& text)
{
	SystemMessageBox::warning(nullptr, QString::fromLocal8Bit(title.c_str()), QString::fromLocal8Bit(text.c_str()));
}

void RobloxWndHost::quit()
{
	QCoreApplication::quit();
}

bool RobloxWndHost::isGameLayout() const
{
	return theApp.mainFrame()->isGameLayout();
}

std::shared_ptr<RBX::DataModel> RobloxWndHost::activeDataModel() const
{
	return ActiveDocView::activeDataModel();
}

std::vector<UserInput::Accelerator> RobloxWndHost::accelerators() const
{
	std::vector<UserInput::Accelerator> accelerators;
	for (const Resources::Accelerator& accel : Resources::accelerators(mainResourceId)) {
		accelerators.push_back(
			{accel.key,
			 accel.id,
			 (accel.flags & Resources::ACCEL_SHIFT) != 0,
			 (accel.flags & Resources::ACCEL_CONTROL) != 0,
			 (accel.flags & Resources::ACCEL_ALT) != 0}
		);
	}
	return accelerators;
}

void RobloxWndHost::postCommand(unsigned id)
{
	theApp.mainFrame()->postCommand(id);
}
