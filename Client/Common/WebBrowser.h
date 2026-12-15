#ifndef WEBBROWSER_H
#define WEBBROWSER_H

#include <cstdint>
#include <functional>
#include <memory>
#include <nlohmann/json.hpp>
#include <string>

class CExternal;
class CExternalObjects;

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX 1
#endif
// clang-format off
#include <windows.h>
#include <objbase.h>
#include <exdisp.h>
// clang-format on
#else
enum
{
	CSC_UPDATECOMMANDS = -1,
	CSC_NAVIGATEFORWARD = 1,
	CSC_NAVIGATEBACK = 2,
};
#endif

class WebBrowser
{
public:
	class Host
	{
	public:
		virtual std::shared_ptr<CExternal> OnGetExternal();
		virtual void OnBeforeNavigate2(const std::string& url, const std::string& targetFrameName, bool* cancel);
		virtual void OnNavigateComplete2(const std::string& url) {}
		virtual void OnDocumentComplete(const std::string& url) {}
		virtual void OnTitleChange(const std::string& text) {}
		virtual void OnCommandStateChange(int command, bool enable) {}
		virtual void OnWindowClosing(const std::string& dialogResult) {}
		virtual void OnBrowserFocus() {}
		virtual void OnHostEvent(const std::string& name, const nlohmann::json& value) {}
		virtual void post(std::function<void()> function) = 0;

	protected:
		~Host() = default;
	};

	explicit WebBrowser(Host& host);
	WebBrowser(const WebBrowser&) = delete;
	WebBrowser& operator=(const WebBrowser&) = delete;
	~WebBrowser();

	static std::string quoteScriptString(const std::string& text);
	static void pump();
	static bool needsPump();

	bool create(uint64_t parent, int x, int y, int width, int height);
	void destroy();
	uint64_t parent() const { return m_parent; }

	void setBounds(int x, int y, int width, int height);
	void show(bool shown);
	void navigate(const std::string& url, const std::string& targetFrameName = std::string());
	void setHtml(const std::string& html);
	void executeScript(const std::string& script);
	void setScriptsEnabled(bool enabled);
	void installBridge();
	void resetExternal();
	void goBack();
	void goForward();
	void refresh();
	void stop();
	void activate(bool active);
	void setFocused(bool focused);
	bool focused() const { return m_focused; }
	bool busy() const { return m_busy; }
	const std::string& locationUrl() const { return m_locationUrl; }

#if !defined(_WIN32) && !defined(__EMSCRIPTEN__)
	static WebBrowser* findByParent(uint64_t parent);
	static WebBrowser* findByFocus();
	static bool requestsFocus(uint32_t messageType, long message);
	static void hookEvents();

	void focusRequested();
	void forwardKey(
		bool press, uint32_t keycode, uint32_t state, uint32_t time, uint32_t root, int x, int y, int rootX, int rootY
	);
#endif

private:
	static void openExternal(const std::string& url);
	struct Engine;

	std::string bridgeInitScript() const;
	std::string OnBridgeRequest(const std::string& request);

	Host& m_host;
	std::unique_ptr<Engine> m_engine;
	std::unique_ptr<CExternalObjects> m_externalObjects;
	std::string m_locationUrl;
	std::string m_pendingUrl;
	std::string m_pendingHtml;
	uint64_t m_parent = 0;
	bool m_busy = false;
	bool m_scriptsEnabled = true;
	bool m_ready = false;
	bool m_focused = false;
};

#endif // WEBBROWSER_H
