#include "HtmlView.h"

#include "Roblox.h"

CHtmlView::CHtmlView(CRobloxApp& app) : m_app(app), m_browser(*this), m_alive(std::make_shared<bool>(true))
{
}

CHtmlView::~CHtmlView()
{
	m_browser.destroy();
	if (m_frame) {
		m_frame->setListener(nullptr);
		m_frame->setModal(false);
	}
}

bool CHtmlView::create(uint64_t parent, int x, int y, int width, int height)
{
	return m_browser.create(parent, x, y, width, height);
}

bool CHtmlView::createFrame(
	RBX::Platform::WindowStyle style, RBX::Platform::Window& owner, int x, int y, int width, int height
)
{
	m_frame = std::make_unique<RBX::Platform::Window>(m_app.video(), style);
	m_frame->setListener(this);
	m_frame->setParent(&owner);
	m_frame->setSize(width, height);
	m_frame->setPosition(x, y);
	m_frame->show();
	return create(m_frame->handle(), 0, 0, m_frame->width(), m_frame->height());
}

void CHtmlView::setBounds(int x, int y, int width, int height)
{
	m_browser.setBounds(x, y, width, height);
}

void CHtmlView::Navigate(const std::string& url)
{
	m_browser.navigate(url);
}

void CHtmlView::OnTitleChange(const std::string& text)
{
	if (m_frame) {
		m_frame->setTitle(text.c_str());
	}
}

void CHtmlView::OnWindowClosing(const std::string& dialogResult)
{
	OnClose();
}

void CHtmlView::OnClose()
{
	m_app.closeFrame(this);
}

void CHtmlView::post(std::function<void()> function)
{
	m_app.post(m_alive, std::move(function));
}

void CHtmlView::onEvent(const RBX::Platform::Event& event)
{
	using Type = RBX::Platform::Event::Type;

	switch (event.type) {
	case Type::Resized:
		m_browser.setBounds(0, 0, m_frame->width(), m_frame->height());
		break;
	case Type::FocusGained:
		m_browser.activate(true);
		m_browser.setFocused(true);
		break;
	case Type::FocusLost:
		m_browser.setFocused(false);
		m_browser.activate(false);
		break;
	case Type::CloseRequested:
		OnClose();
		break;
	default:
		break;
	}
}
