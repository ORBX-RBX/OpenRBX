#ifndef ROBLOXWNDHOST_H
#define ROBLOXWNDHOST_H

#include "RobloxWnd.h"

#include <QWidget>
#include <memory>
#include <string>
#include <vector>

class CWorkspace;
class QWindow;

class RobloxWndHost : public QWidget, private CRobloxWnd::Host, private UserInput::Host
{
public:
	RobloxWndHost(bool alpha, QWidget* parent);
	~RobloxWndHost() override;

	bool create();
	void buildGui() { m_wnd.buildGui(); }
	void setActive(bool active) { m_wnd.setActive(active); }
	void setWorkspace(CWorkspace* workspace) { m_wnd.setWorkspace(workspace); }
	void takeFocus() override;

protected:
	bool eventFilter(QObject* watched, QEvent* event) override;
	void resizeEvent(QResizeEvent* event) override;

private:
	void attach(RBX::Platform::Window& window) override;
	void detach() override;
	void post(std::function<void()> function) override;
	bool isShown() const override;
	bool isAtScreenOrigin() const override;
	bool hasViewportFocus() const override;
	void focusChanged(bool focused) override {}
	void requestClose() override;
	void warning(const std::string& title, const std::string& text) override;
	void quit() override;
	bool preTranslateEvent(const RBX::Platform::Event& event) override { return false; }

	bool isGameLayout() const override;
	std::shared_ptr<RBX::DataModel> activeDataModel() const override;
	std::vector<UserInput::Accelerator> accelerators() const override;
	void postCommand(unsigned id) override;

	void onFocusChanged(QWidget* now);

	QWindow* m_foreign;
	QWidget* m_container;
	CRobloxWnd m_wnd;
};

#endif // ROBLOXWNDHOST_H
