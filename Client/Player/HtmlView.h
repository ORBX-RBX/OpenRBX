#ifndef HTMLVIEW_H
#define HTMLVIEW_H

#include "WebBrowser.h"
#include "platform/Window.h"

#include <memory>
#include <string>

class CRobloxApp;

class CHtmlView : protected WebBrowser::Host, private RBX::Platform::Listener
{
public:
	explicit CHtmlView(CRobloxApp& app);
	CHtmlView(const CHtmlView&) = delete;
	CHtmlView& operator=(const CHtmlView&) = delete;
	virtual ~CHtmlView();

	bool create(uint64_t parent, int x, int y, int width, int height);
	bool createFrame(
		RBX::Platform::WindowStyle style, RBX::Platform::Window& owner, int x, int y, int width, int height
	);
	void setBounds(int x, int y, int width, int height);
	void Navigate(const std::string& url);
	RBX::Platform::Window* frame() const { return m_frame.get(); }

protected:
	void OnTitleChange(const std::string& text) override;
	void OnWindowClosing(const std::string& dialogResult) override;
	void post(std::function<void()> function) override;

	virtual void OnClose();

	CRobloxApp& m_app;
	WebBrowser m_browser;

private:
	void onEvent(const RBX::Platform::Event& event) override;

	std::shared_ptr<bool> m_alive;
	std::unique_ptr<RBX::Platform::Window> m_frame;
};

#endif // HTMLVIEW_H
