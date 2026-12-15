#include "WebBrowser.h"

#include "External.h"
#include "util/Http.h"

#include <SDL3/SDL_misc.h>
#include <SDL3/SDL_system.h>
#include <algorithm>
#include <cstdio>
#include <utility>

#ifdef _WIN32
#include <shlwapi.h>
#include <webview/webview.h>
#include <wrl.h>

using Microsoft::WRL::Callback;
using Microsoft::WRL::ComPtr;
#elif defined(__EMSCRIPTEN__)
#include <cstring>
#include <emscripten/proxying.h>
#include <map>
#include <pthread.h>
#else
#include <gtk/gtkx.h>
#include <map>
#include <webview/webview.h>
#endif

static const char* const bridgeScript =
	R"js((function () {
	var bridge = "%BRIDGE%";
	var systemColors = %COLORS%;
	function invoke(request) {
)js"
#ifdef __EMSCRIPTEN__
	R"js(		var response = JSON.parse(top.rbxBrowserRequest(bridge, JSON.stringify(request)));
)js"
#else
	R"js(		var xhr = new XMLHttpRequest();
		xhr.open("POST", bridge, false);
		xhr.setRequestHeader("Content-Type", "text/plain");
		xhr.send(JSON.stringify(request));
		var response = JSON.parse(xhr.responseText);
)js"
#endif
	R"js(		if (response.error !== undefined) {
			throw new Error(response.error);
		}
		return decode(response.value);
	}
	function decode(value) {
		if (value !== null && typeof value === "object") {
			if (value.__rbxobject !== undefined) {
				return wrap(value.__rbxobject, value.members);
			}
			if (value.__rbxsafearray !== undefined) {
				return { __rbxsafearray: value.__rbxsafearray.map(decode) };
			}
		}
		return value;
	}
	function wrap(id, members) {
		var object = {};
		Object.keys(members).forEach(function (name) {
			if (members[name] === "method") {
				object[name] = function () {
					return invoke({ kind: "call", object: id, name: name, args: Array.prototype.slice.call(arguments) });
				};
			} else {
				Object.defineProperty(object, name, {
					get: function () {
						return invoke({ kind: "get", object: id, name: name });
					}
				});
			}
		});
		return object;
	}
	window.VBArray = function (array) {
		this.items = array.__rbxsafearray;
	};
	window.VBArray.prototype.toArray = function () {
		return this.items.slice();
	};
	window.VBArray.prototype.getItem = function (index) {
		return this.items[index];
	};
	window.VBArray.prototype.lbound = function () {
		return 0;
	};
	window.VBArray.prototype.ubound = function () {
		return this.items.length - 1;
	};
	window.VBArray.prototype.dimensions = function () {
		return 1;
	};
	var root = null;
	Object.defineProperty(window, "external", {
		configurable: true,
		get: function () {
			if (root === null) {
				root = wrap(0, invoke({ kind: "members", object: 0 }));
			}
			return root;
		}
	});
	window.rbxHostEvent = function (name, value) {
		invoke({ kind: "event", object: 0, name: name, value: value });
	};
	window.close = function () {
		var element = document.getElementById("DialogResult");
		invoke({ kind: "close", object: 0, result: element ? String(element.value) : "" });
	};
	document.addEventListener("DOMContentLoaded", function () {
		var style = document.createElement("style");
		var chevron = function (points, color) {
			return "url(\"data:image/svg+xml," + encodeURIComponent(
				"<svg xmlns='http://www.w3.org/2000/svg' width='17' height='35'><polyline points='" + points +
				"' fill='none' stroke='" + color + "' stroke-width='2'/></svg>") + "\")";
		};
		var up = "3.5,25.5 8.5,20.5 13.5,25.5";
		var down = "3.5,9.5 8.5,14.5 13.5,9.5";
		style.textContent = "body { margin: 15px 10px; } p { margin: 19px 0; } p:first-child { margin-top: 0; } " +
			"a { color: #0066CC; } textarea { overflow-y: scroll; resize: none; box-sizing: border-box; " +
			"vertical-align: bottom; border: 1px solid #ABADB3; } " +
			"button, input[type=button], input[type=submit] { background: #E1E1E1; border: 1px solid #ADADAD; " +
			"border-radius: 0; color: #000000; } " +
			"button:hover, input[type=button]:hover, input[type=submit]:hover { background: #E5F1FB; " +
			"border-color: #0078D7; } " +
			"::-webkit-scrollbar { width: 17px; height: 17px; background: #F0F0F0; } " +
			"::-webkit-scrollbar-thumb { background: #CDCDCD; border: 1px solid #F0F0F0; } " +
			"::-webkit-scrollbar-thumb:hover { background: #A6A6A6; } " +
			"::-webkit-scrollbar-thumb:active { background: #606060; } " +
			"::-webkit-scrollbar-button:vertical { height: 35px; background-color: #F0F0F0; " +
			"background-repeat: no-repeat; } " +
			"::-webkit-scrollbar-button:vertical:start:increment, " +
			"::-webkit-scrollbar-button:vertical:end:decrement { display: none; } " +
			"::-webkit-scrollbar-button:vertical:decrement { background-image: " + chevron(up, "#606060") + "; } " +
			"::-webkit-scrollbar-button:vertical:increment { background-image: " + chevron(down, "#606060") + "; } " +
			"::-webkit-scrollbar-button:vertical:hover { background-color: #DADADA; }";
		document.head.insertBefore(style, document.head.firstChild);

		var elements = document.querySelectorAll("[bgcolor]");
		for (var i = 0; i < elements.length; i++) {
			var color = elements[i].getAttribute("bgcolor");
			var systemColor = systemColors[color.toLowerCase()];
			if (systemColor) {
				elements[i].style.backgroundColor = systemColor;
			}
			else if (CSS.supports("background-color", color)) {
				elements[i].style.backgroundColor = color;
			}
		}
	});
})();)js";

#ifdef _WIN32
static const char* const bridgeUrl = "https://rbx.external/";

static std::string fromWide(LPWSTR text)
{
	std::string result;
	int length = WideCharToMultiByte(CP_UTF8, 0, text, -1, nullptr, 0, nullptr, nullptr);
	if (length > 1) {
		result.resize(length - 1);
		WideCharToMultiByte(CP_UTF8, 0, text, -1, result.data(), length, nullptr, nullptr);
	}
	CoTaskMemFree(text);
	return result;
}

struct WebBrowser::Engine
{
	webview_t webview = nullptr;
	ComPtr<ICoreWebView2Controller> controller;
	ComPtr<ICoreWebView2> core;
	ComPtr<ICoreWebView2Environment> environment;
	HWND widget = nullptr;
};
#elif defined(__EMSCRIPTEN__)
extern "C"
{
	void rbxBrowserCreate(
		int id,
		int parent,
		char* (*request)(int id, const char* text),
		bool (*navigating)(int id, const char* url, bool nested),
		void (*event)(int id, int kind, const char* text)
	);
	void rbxBrowserDestroy(int id);
	void rbxBrowserSetBounds(int id, int x, int y, int width, int height);
	void rbxBrowserShow(int id, bool shown);
	void rbxBrowserSetScript(int id, char* script);
	void rbxBrowserSetScriptsEnabled(int id, bool enabled);
	void rbxBrowserNavigate(int id, char* url);
	void rbxBrowserSetHtml(int id, char* html);
	void rbxBrowserExecuteScript(int id, char* script);
	void rbxBrowserTraverse(int id, int delta);
	void rbxBrowserRefresh(int id);
	void rbxBrowserStop(int id);
	void rbxBrowserFocus(int id);
}

enum
{
	BrowserLoaded = 0,
	BrowserTitleChanged = 1,
	BrowserFocused = 2,
	BrowserHistoryChanged = 3,
};

struct WebBrowser::Engine
{
	int id = 0;

	static std::map<int, WebBrowser*>& views()
	{
		static std::map<int, WebBrowser*> registry;
		return registry;
	}

	static WebBrowser* find(int id)
	{
		auto it = views().find(id);
		return it != views().end() ? it->second : nullptr;
	}

	static emscripten::ProxyingQueue& queue()
	{
		static emscripten::ProxyingQueue queue;
		return queue;
	}

	static pthread_t& thread()
	{
		static pthread_t thread;
		return thread;
	}

	static char* request(int id, const char* text)
	{
		std::string reply = "{\"error\":\"no view\"}";
		queue().proxySync(thread(), [&reply, id, text]() {
			if (WebBrowser* owner = find(id)) {
				reply = owner->OnBridgeRequest(text);
			}
		});
		return strdup(reply.c_str());
	}

	static bool navigating(int id, const char* url, bool nested)
	{
		bool cancel = false;
		queue().proxySync(thread(), [&cancel, id, url, nested]() {
			if (WebBrowser* owner = find(id)) {
				owner->m_host.OnBeforeNavigate2(url, nested ? "_frame" : std::string(), &cancel);
				if (!cancel && !nested) {
					owner->m_busy = true;
				}
			}
		});
		return cancel;
	}

	static void event(int id, int kind, const char* text)
	{
		queue().proxyAsync(thread(), [id, kind, text = std::string(text)]() {
			WebBrowser* owner = find(id);
			if (!owner) {
				return;
			}

			switch (kind) {
			case BrowserLoaded:
				owner->m_locationUrl = text;
				owner->m_busy = false;
				owner->m_host.OnNavigateComplete2(text);
				owner->m_host.OnDocumentComplete(text);
				break;
			case BrowserTitleChanged:
				owner->m_host.OnTitleChange(text);
				break;
			case BrowserFocused:
				owner->m_host.OnBrowserFocus();
				break;
			case BrowserHistoryChanged:
				owner->m_host.OnCommandStateChange(CSC_NAVIGATEBACK, text[0] == '1');
				owner->m_host.OnCommandStateChange(CSC_NAVIGATEFORWARD, text[1] == '1');
				owner->m_host.OnCommandStateChange(CSC_UPDATECOMMANDS, true);
				break;
			}
		});
	}
};
#else
static const char* const bridgeUrl = "rbx-external://bridge/";

enum
{
	XEMBED_FOCUS_CURRENT = 0,
	XEMBED_WINDOW_ACTIVATE = 1,
	XEMBED_WINDOW_DEACTIVATE = 2,
	XEMBED_REQUEST_FOCUS = 3,
	XEMBED_FOCUS_IN = 4,
	XEMBED_FOCUS_OUT = 5,
};

static Display* gdkDisplay()
{
	return GDK_DISPLAY_XDISPLAY(gdk_display_get_default());
}

static Atom xembedAtom()
{
	static Atom atom = XInternAtom(gdkDisplay(), "_XEMBED", False);
	return atom;
}

static bool gtkInitialized = false;

struct WebBrowser::Engine
{
	webview_t webview = nullptr;
	GtkWidget* plug = nullptr;
	WebKitWebView* view = nullptr;
	Window plugWindow = 0;

	static std::map<WebKitWebView*, WebBrowser*>& views()
	{
		static std::map<WebKitWebView*, WebBrowser*> registry;
		return registry;
	}

	static WebBrowser* find(WebKitWebView* view)
	{
		auto it = views().find(view);
		return it != views().end() ? it->second : nullptr;
	}

	void send(long message, long detail = 0)
	{
		XEvent event = {};
		event.xclient.type = ClientMessage;
		event.xclient.window = plugWindow;
		event.xclient.message_type = xembedAtom();
		event.xclient.format = 32;
		event.xclient.data.l[0] = CurrentTime;
		event.xclient.data.l[1] = message;
		event.xclient.data.l[2] = detail;
		XSendEvent(gdkDisplay(), plugWindow, False, NoEventMask, &event);
		XFlush(gdkDisplay());
	}

	static void bridgeRequest(WebKitURISchemeRequest* request, gpointer)
	{
		std::string body;
		if (GInputStream* input = webkit_uri_scheme_request_get_http_body(request)) {
			char buffer[4096];
			gssize read;
			while ((read = g_input_stream_read(input, buffer, sizeof(buffer), nullptr, nullptr)) > 0) {
				body.append(buffer, read);
			}
			g_object_unref(input);
		}

		WebBrowser* owner = find(webkit_uri_scheme_request_get_web_view(request));
		std::string reply = owner ? owner->OnBridgeRequest(body) : std::string("{\"error\":\"no view\"}");
		GBytes* bytes = g_bytes_new(reply.data(), reply.size());
		GInputStream* stream = g_memory_input_stream_new_from_bytes(bytes);
		WebKitURISchemeResponse* response = webkit_uri_scheme_response_new(stream, reply.size());
		webkit_uri_scheme_response_set_status(response, 200, "OK");
		webkit_uri_scheme_response_set_content_type(response, "application/json");
		SoupMessageHeaders* headers = soup_message_headers_new(SOUP_MESSAGE_HEADERS_RESPONSE);
		soup_message_headers_append(headers, "Access-Control-Allow-Origin", "*");
		webkit_uri_scheme_response_set_http_headers(response, headers);
		webkit_uri_scheme_request_finish_with_response(request, response);
		g_object_unref(response);
		g_object_unref(stream);
		g_bytes_unref(bytes);
	}

	static gboolean decidePolicy(
		WebKitWebView* view, WebKitPolicyDecision* decision, WebKitPolicyDecisionType type, gpointer
	)
	{
		WebBrowser* owner = find(view);
		if (!owner) {
			return FALSE;
		}

		if (type == WEBKIT_POLICY_DECISION_TYPE_NEW_WINDOW_ACTION) {
			WebKitURIRequest* request =
				webkit_navigation_policy_decision_get_request(WEBKIT_NAVIGATION_POLICY_DECISION(decision));
			owner->navigate(webkit_uri_request_get_uri(request), "_blank");
			webkit_policy_decision_ignore(decision);
			return TRUE;
		}

		if (type == WEBKIT_POLICY_DECISION_TYPE_RESPONSE) {
			WebKitResponsePolicyDecision* response = WEBKIT_RESPONSE_POLICY_DECISION(decision);
			if (webkit_response_policy_decision_is_main_frame_main_resource(response)) {
				return FALSE;
			}

			WebKitURIRequest* request = webkit_response_policy_decision_get_request(response);
			bool cancel = false;
			owner->m_host.OnBeforeNavigate2(webkit_uri_request_get_uri(request), "_frame", &cancel);
			if (cancel) {
				webkit_policy_decision_ignore(decision);
				return TRUE;
			}
		}
		return FALSE;
	}

	static void loadChanged(WebKitWebView* view, WebKitLoadEvent event, gpointer)
	{
		WebBrowser* owner = find(view);
		if (!owner) {
			return;
		}

		const char* uri = webkit_web_view_get_uri(view);
		std::string url = uri ? uri : "";
		if (event == WEBKIT_LOAD_STARTED || event == WEBKIT_LOAD_REDIRECTED) {
			if (url.starts_with("data:")) {
				return;
			}

			bool cancel = false;
			owner->m_host.OnBeforeNavigate2(url, std::string(), &cancel);
			if (cancel) {
				webkit_web_view_stop_loading(view);
			}
			else {
				owner->m_busy = true;
			}
		}
		else if (event == WEBKIT_LOAD_FINISHED) {
			owner->m_locationUrl = url;
			owner->m_busy = false;
			owner->m_host.OnNavigateComplete2(url);
			owner->m_host.OnDocumentComplete(url);
		}
	}

	static void titleChanged(WebKitWebView* view, GParamSpec*, gpointer)
	{
		if (WebBrowser* owner = find(view)) {
			const char* title = webkit_web_view_get_title(view);
			owner->m_host.OnTitleChange(title ? title : "");
		}
	}

	static void historyChanged(WebKitBackForwardList*, WebKitBackForwardListItem*, gpointer, gpointer data)
	{
		WebKitWebView* view = static_cast<WebKitWebView*>(data);
		if (WebBrowser* owner = find(view)) {
			owner->m_host.OnCommandStateChange(CSC_NAVIGATEBACK, webkit_web_view_can_go_back(view));
			owner->m_host.OnCommandStateChange(CSC_NAVIGATEFORWARD, webkit_web_view_can_go_forward(view));
			owner->m_host.OnCommandStateChange(CSC_UPDATECOMMANDS, true);
		}
	}

	static void closeRequested(WebKitWebView* view, gpointer)
	{
		if (WebBrowser* owner = find(view)) {
			owner->m_host.OnWindowClosing(std::string());
		}
	}
};

WebBrowser* WebBrowser::findByParent(uint64_t parent)
{
	for (auto& [view, owner] : Engine::views()) {
		if (owner->m_parent == parent) {
			return owner;
		}
	}
	return nullptr;
}

WebBrowser* WebBrowser::findByFocus()
{
	for (auto& [view, owner] : Engine::views()) {
		if (owner->m_focused) {
			return owner;
		}
	}
	return nullptr;
}

bool WebBrowser::requestsFocus(uint32_t messageType, long message)
{
	return gtkInitialized && messageType == xembedAtom() && message == XEMBED_REQUEST_FOCUS;
}

void WebBrowser::focusRequested()
{
	m_host.OnBrowserFocus();
}

static bool SDLCALL x11EventHook(void*, XEvent* event)
{
	if (event->type == ClientMessage &&
		WebBrowser::requestsFocus(event->xclient.message_type, event->xclient.data.l[1])) {
		if (WebBrowser* browser = WebBrowser::findByParent(event->xclient.window)) {
			browser->focusRequested();
			return false;
		}
	}
	else if (event->type == KeyPress || event->type == KeyRelease) {
		WebBrowser* browser = WebBrowser::findByFocus();
		if (browser && browser->parent() == event->xkey.window) {
			browser->forwardKey(
				event->type == KeyPress,
				event->xkey.keycode,
				event->xkey.state,
				event->xkey.time,
				event->xkey.root,
				event->xkey.x,
				event->xkey.y,
				event->xkey.x_root,
				event->xkey.y_root
			);
			return false;
		}
	}
	return true;
}

void WebBrowser::hookEvents()
{
	SDL_SetX11EventHook(x11EventHook, nullptr);
}

void WebBrowser::forwardKey(
	bool press, uint32_t keycode, uint32_t state, uint32_t time, uint32_t root, int x, int y, int rootX, int rootY
)
{
	if (!m_engine || !m_engine->plugWindow) {
		return;
	}

	XEvent forwarded = {};
	forwarded.xkey.type = press ? KeyPress : KeyRelease;
	forwarded.xkey.display = gdkDisplay();
	forwarded.xkey.window = m_engine->plugWindow;
	forwarded.xkey.root = root;
	forwarded.xkey.time = time;
	forwarded.xkey.x = x;
	forwarded.xkey.y = y;
	forwarded.xkey.x_root = rootX;
	forwarded.xkey.y_root = rootY;
	forwarded.xkey.state = state;
	forwarded.xkey.keycode = keycode;
	forwarded.xkey.same_screen = True;
	XSendEvent(gdkDisplay(), m_engine->plugWindow, False, NoEventMask, &forwarded);
	XFlush(gdkDisplay());
}
#endif

std::shared_ptr<CExternal> WebBrowser::Host::OnGetExternal()
{
	return nullptr;
}

void WebBrowser::Host::OnBeforeNavigate2(const std::string& url, const std::string& targetFrameName, bool* cancel)
{
	if (!RBX::Http::trustCheck(url.c_str())) {
		*cancel = true;
	}
}

void WebBrowser::activate(bool active)
{
#if !defined(_WIN32) && !defined(__EMSCRIPTEN__)
	if (m_engine && m_engine->plugWindow) {
		m_engine->send(active ? XEMBED_WINDOW_ACTIVATE : XEMBED_WINDOW_DEACTIVATE);
	}
#endif
}

void WebBrowser::setFocused(bool focused)
{
	if (m_focused == focused) {
		return;
	}

	m_focused = focused;
#ifdef _WIN32
	if (focused && m_engine && m_engine->controller) {
		m_engine->controller->MoveFocus(COREWEBVIEW2_MOVE_FOCUS_REASON_PROGRAMMATIC);
	}
#elif defined(__EMSCRIPTEN__)
	if (focused && m_engine) {
		rbxBrowserFocus(m_engine->id);
	}
#else
	if (m_engine && m_engine->plugWindow) {
		if (focused) {
			m_engine->send(XEMBED_FOCUS_IN, XEMBED_FOCUS_CURRENT);
		}
		else {
			m_engine->send(XEMBED_FOCUS_OUT);
		}
	}
#endif
}

std::string WebBrowser::quoteScriptString(const std::string& text)
{
	return CExternalObjects::Encode(text);
}

void WebBrowser::openExternal(const std::string& url)
{
	if (url.starts_with("http://") || url.starts_with("https://")) {
		SDL_OpenURL(url.c_str());
	}
}

void WebBrowser::pump()
{
#if !defined(_WIN32) && !defined(__EMSCRIPTEN__)
	if (gtkInitialized) {
		while (g_main_context_iteration(nullptr, FALSE)) {
		}
	}
#endif
}

bool WebBrowser::needsPump()
{
#if defined(_WIN32) || defined(__EMSCRIPTEN__)
	return false;
#else
	return gtkInitialized && !Engine::views().empty();
#endif
}

static std::string systemColorTable()
{
	struct SystemColor
	{
		const char* name;
		int index;
		uint32_t fallback;
	};
	static const SystemColor colors[] = {
		{"activecaption", 2, 0x99B4D1},
		{"buttonface", 15, 0xF0F0F0},
		{"buttonhighlight", 20, 0xFFFFFF},
		{"buttonshadow", 16, 0xA0A0A0},
		{"buttontext", 18, 0x000000},
		{"captiontext", 9, 0x000000},
		{"graytext", 17, 0x6D6D6D},
		{"highlight", 13, 0x0078D7},
		{"highlighttext", 14, 0xFFFFFF},
		{"inactivecaption", 3, 0xBFCDDB},
		{"inactivecaptiontext", 19, 0x000000},
		{"infobackground", 24, 0xFFFFE1},
		{"infotext", 23, 0x000000},
		{"menutext", 7, 0x000000},
		{"threeddarkshadow", 21, 0x696969},
		{"threedface", 15, 0xF0F0F0},
		{"threedhighlight", 20, 0xFFFFFF},
		{"threedlightshadow", 22, 0xE3E3E3},
		{"threedshadow", 16, 0xA0A0A0},
		{"window", 5, 0xFFFFFF},
		{"windowtext", 8, 0x000000},
	};

	nlohmann::json table = nlohmann::json::object();
	for (const SystemColor& color : colors) {
#ifdef _WIN32
		COLORREF value = GetSysColor(color.index);
		uint32_t rgb = (GetRValue(value) << 16) | (GetGValue(value) << 8) | GetBValue(value);
#else
		uint32_t rgb = color.fallback;
#endif
		char name[8];
		std::snprintf(name, sizeof(name), "#%06x", rgb);
		table[color.name] = name;
	}
	return table.dump();
}

WebBrowser::WebBrowser(Host& host) : m_host(host)
{
}

WebBrowser::~WebBrowser()
{
	destroy();
}

std::string WebBrowser::bridgeInitScript() const
{
	std::string script = bridgeScript;
#ifdef __EMSCRIPTEN__
	script.replace(script.find("%BRIDGE%"), 8, std::to_string(m_engine->id));
#else
	script.replace(script.find("%BRIDGE%"), 8, bridgeUrl);
#endif
	script.replace(script.find("%COLORS%"), 8, systemColorTable());
	return script;
}

void WebBrowser::destroy()
{
#ifdef __EMSCRIPTEN__
	const bool created = m_engine != nullptr;
#else
	const bool created = m_engine && m_engine->webview;
#endif
	if (!created) {
		m_ready = false;
		return;
	}
#ifdef _WIN32
	webview_destroy(m_engine->webview);
#elif defined(__EMSCRIPTEN__)
	Engine::views().erase(m_engine->id);
	rbxBrowserDestroy(m_engine->id);
#else
	Engine::views().erase(m_engine->view);
	webview_destroy(m_engine->webview);
	gtk_widget_destroy(m_engine->plug);
	XSync(gdkDisplay(), False);
#endif
	m_engine.reset();
	m_ready = false;
	m_focused = false;
}

void WebBrowser::setBounds(int x, int y, int width, int height)
{
	width = std::max<int>(1, width);
	height = std::max<int>(1, height);
#ifdef _WIN32
	if (m_engine && m_engine->widget) {
		MoveWindow(m_engine->widget, x, y, width, height, TRUE);
	}
#elif defined(__EMSCRIPTEN__)
	if (m_engine) {
		rbxBrowserSetBounds(m_engine->id, x, y, width, height);
	}
#else
	if (m_engine && m_engine->plugWindow) {
		XMoveResizeWindow(gdkDisplay(), m_engine->plugWindow, x, y, width, height);
		XFlush(gdkDisplay());
	}
#endif
}

void WebBrowser::show(bool shown)
{
#ifdef _WIN32
	if (m_engine && m_engine->widget) {
		ShowWindow(m_engine->widget, shown ? SW_SHOW : SW_HIDE);
	}
#elif defined(__EMSCRIPTEN__)
	if (m_engine) {
		rbxBrowserShow(m_engine->id, shown);
	}
#else
	if (m_engine && m_engine->plugWindow) {
		if (shown) {
			XMapWindow(gdkDisplay(), m_engine->plugWindow);
		}
		else {
			XUnmapWindow(gdkDisplay(), m_engine->plugWindow);
		}
		XFlush(gdkDisplay());
	}
#endif
}

void WebBrowser::setScriptsEnabled(bool enabled)
{
	m_scriptsEnabled = enabled;
#ifdef _WIN32
	if (m_engine && m_engine->core) {
		ComPtr<ICoreWebView2Settings> settings;
		if (SUCCEEDED(m_engine->core->get_Settings(&settings))) {
			settings->put_IsScriptEnabled(enabled);
		}
	}
#elif defined(__EMSCRIPTEN__)
	if (m_engine) {
		rbxBrowserSetScriptsEnabled(m_engine->id, enabled);
	}
#else
	if (m_engine && m_engine->view) {
		webkit_settings_set_enable_javascript(webkit_web_view_get_settings(m_engine->view), enabled);
	}
#endif
}

void WebBrowser::installBridge()
{
	executeScript(bridgeInitScript());
}

void WebBrowser::resetExternal()
{
	m_externalObjects.reset();
}

std::string WebBrowser::OnBridgeRequest(const std::string& request)
{
	nlohmann::json call = nlohmann::json::parse(request, nullptr, false);
	std::string kind = call.is_object() ? call.value("kind", std::string()) : std::string();
	if (kind == "event") {
		std::string name = call.value("name", std::string());
		nlohmann::json value = call.contains("value") ? call["value"] : nlohmann::json();
		Host& host = m_host;
		m_host.post([&host, name, value]() { host.OnHostEvent(name, value); });
		return "{\"value\":null}";
	}

	if (kind == "close") {
		std::string result =
			call.contains("result") && call["result"].is_string() ? call["result"].get<std::string>() : std::string();
		Host& host = m_host;
		m_host.post([&host, result]() { host.OnWindowClosing(result); });
		return "{\"value\":null}";
	}

	if (!m_externalObjects) {
		std::shared_ptr<CExternal> external = m_host.OnGetExternal();
		if (!external) {
			return "{\"error\":\"window.external is not available\"}";
		}
		m_externalObjects.reset(new CExternalObjects(external));
	}
	return m_externalObjects->Dispatch(request, m_locationUrl);
}

bool WebBrowser::create(uint64_t parent, int x, int y, int width, int height)
{
	destroy();
	m_engine.reset(new Engine);
	m_parent = parent;

#ifdef _WIN32
	m_engine->webview = webview_create(0, reinterpret_cast<HWND>(parent));
	if (m_engine->webview == nullptr) {
		m_engine.reset();
		return false;
	}

	m_engine->widget =
		static_cast<HWND>(webview_get_native_handle(m_engine->webview, WEBVIEW_NATIVE_HANDLE_KIND_UI_WIDGET));
	m_engine->controller = static_cast<ICoreWebView2Controller*>(
		webview_get_native_handle(m_engine->webview, WEBVIEW_NATIVE_HANDLE_KIND_BROWSER_CONTROLLER)
	);
	m_engine->controller->get_CoreWebView2(&m_engine->core);

	ComPtr<ICoreWebView2_2> core2;
	if (SUCCEEDED(m_engine->core.As(&core2))) {
		core2->get_Environment(&m_engine->environment);
	}

	ComPtr<ICoreWebView2_13> core13;
	ComPtr<ICoreWebView2Profile> profile;
	if (SUCCEEDED(m_engine->core.As(&core13)) && SUCCEEDED(core13->get_Profile(&profile))) {
		profile->put_PreferredColorScheme(COREWEBVIEW2_PREFERRED_COLOR_SCHEME_LIGHT);
	}

	ComPtr<ICoreWebView2Controller2> controller2;
	if (SUCCEEDED(m_engine->controller.As(&controller2))) {
		controller2->put_DefaultBackgroundColor(COREWEBVIEW2_COLOR{255, 255, 255, 255});
	}

	std::string script = bridgeInitScript();
	webview_init(m_engine->webview, script.c_str());
	setScriptsEnabled(m_scriptsEnabled);

	EventRegistrationToken token;
	m_engine->core->add_NavigationStarting(
		Callback<ICoreWebView2NavigationStartingEventHandler>(
			[this](ICoreWebView2*, ICoreWebView2NavigationStartingEventArgs* args) -> HRESULT {
				LPWSTR uri;
				args->get_Uri(&uri);
				std::string url = fromWide(uri);
				if (url.starts_with("data:")) {
					return S_OK;
				}

				bool cancel = false;
				m_host.OnBeforeNavigate2(url, std::string(), &cancel);
				if (cancel) {
					args->put_Cancel(TRUE);
				}
				else {
					m_busy = true;
				}
				return S_OK;
			}
		).Get(),
		&token
	);
	m_engine->core->add_FrameNavigationStarting(
		Callback<ICoreWebView2NavigationStartingEventHandler>(
			[this](ICoreWebView2*, ICoreWebView2NavigationStartingEventArgs* args) -> HRESULT {
				LPWSTR uri;
				args->get_Uri(&uri);
				bool cancel = false;
				m_host.OnBeforeNavigate2(fromWide(uri), "_frame", &cancel);
				if (cancel) {
					args->put_Cancel(TRUE);
				}
				return S_OK;
			}
		).Get(),
		&token
	);
	m_engine->core->add_NavigationCompleted(
		Callback<ICoreWebView2NavigationCompletedEventHandler>(
			[this](ICoreWebView2* sender, ICoreWebView2NavigationCompletedEventArgs*) -> HRESULT {
				LPWSTR uri;
				sender->get_Source(&uri);
				m_locationUrl = fromWide(uri);
				m_busy = false;
				m_host.OnNavigateComplete2(m_locationUrl);
				m_host.OnDocumentComplete(m_locationUrl);
				return S_OK;
			}
		).Get(),
		&token
	);
	m_engine->core->add_DocumentTitleChanged(
		Callback<ICoreWebView2DocumentTitleChangedEventHandler>([this](ICoreWebView2* sender, IUnknown*) -> HRESULT {
			LPWSTR title;
			sender->get_DocumentTitle(&title);
			m_host.OnTitleChange(fromWide(title));
			return S_OK;
		}).Get(),
		&token
	);
	m_engine->core->add_HistoryChanged(
		Callback<ICoreWebView2HistoryChangedEventHandler>([this](ICoreWebView2* sender, IUnknown*) -> HRESULT {
			BOOL canGoBack = FALSE;
			BOOL canGoForward = FALSE;
			sender->get_CanGoBack(&canGoBack);
			sender->get_CanGoForward(&canGoForward);
			m_host.OnCommandStateChange(CSC_NAVIGATEBACK, canGoBack != FALSE);
			m_host.OnCommandStateChange(CSC_NAVIGATEFORWARD, canGoForward != FALSE);
			m_host.OnCommandStateChange(CSC_UPDATECOMMANDS, true);
			return S_OK;
		}).Get(),
		&token
	);
	m_engine->core->add_NewWindowRequested(
		Callback<ICoreWebView2NewWindowRequestedEventHandler>(
			[this](ICoreWebView2*, ICoreWebView2NewWindowRequestedEventArgs* args) -> HRESULT {
				LPWSTR uri;
				args->get_Uri(&uri);
				args->put_Handled(TRUE);
				navigate(fromWide(uri), "_blank");
				return S_OK;
			}
		).Get(),
		&token
	);
	m_engine->core->add_WindowCloseRequested(
		Callback<ICoreWebView2WindowCloseRequestedEventHandler>([this](ICoreWebView2*, IUnknown*) -> HRESULT {
			m_host.OnWindowClosing(std::string());
			return S_OK;
		}).Get(),
		&token
	);

	m_engine->controller->add_GotFocus(
		Callback<ICoreWebView2FocusChangedEventHandler>([this](ICoreWebView2Controller*, IUnknown*) -> HRESULT {
			m_host.OnBrowserFocus();
			return S_OK;
		}).Get(),
		&token
	);

	std::string pattern = std::string(bridgeUrl) + "*";
	std::wstring filter(pattern.begin(), pattern.end());
	m_engine->core->AddWebResourceRequestedFilter(filter.c_str(), COREWEBVIEW2_WEB_RESOURCE_CONTEXT_ALL);
	m_engine->core->add_WebResourceRequested(
		Callback<ICoreWebView2WebResourceRequestedEventHandler>(
			[this](ICoreWebView2*, ICoreWebView2WebResourceRequestedEventArgs* args) -> HRESULT {
				ComPtr<ICoreWebView2WebResourceRequest> request;
				args->get_Request(&request);

				std::string body;
				ComPtr<IStream> content;
				if (SUCCEEDED(request->get_Content(&content)) && content) {
					char buffer[4096];
					ULONG read = 0;
					while (SUCCEEDED(content->Read(buffer, sizeof(buffer), &read)) && read > 0) {
						body.append(buffer, read);
					}
				}

				std::string reply = OnBridgeRequest(body);
				ComPtr<IStream> stream;
				stream.Attach(SHCreateMemStream(reinterpret_cast<const BYTE*>(reply.data()), UINT(reply.size())));

				ComPtr<ICoreWebView2WebResourceResponse> response;
				m_engine->environment->CreateWebResourceResponse(
					stream.Get(),
					200,
					L"OK",
					L"Content-Type: application/json\r\nAccess-Control-Allow-Origin: *",
					&response
				);
				args->put_Response(response.Get());
				return S_OK;
			}
		).Get(),
		&token
	);

	setBounds(x, y, width, height);
	ShowWindow(m_engine->widget, SW_SHOW);
#elif defined(__EMSCRIPTEN__)
	static int lastId = 0;
	m_engine->id = ++lastId;
	Engine::thread() = pthread_self();
	Engine::views()[m_engine->id] = this;
	rbxBrowserCreate(m_engine->id, static_cast<int>(parent), Engine::request, Engine::navigating, Engine::event);
	rbxBrowserSetScript(m_engine->id, strdup(bridgeInitScript().c_str()));
	setScriptsEnabled(m_scriptsEnabled);
	setBounds(x, y, width, height);
#else
	if (!gtkInitialized) {
		gdk_set_allowed_backends("x11");
		if (!gtk_init_check(nullptr, nullptr)) {
			m_engine.reset();
			return false;
		}

		WebKitWebContext* context = webkit_web_context_get_default();
		webkit_web_context_register_uri_scheme(context, "rbx-external", Engine::bridgeRequest, nullptr, nullptr);
		WebKitSecurityManager* security = webkit_web_context_get_security_manager(context);
		webkit_security_manager_register_uri_scheme_as_cors_enabled(security, "rbx-external");
		webkit_security_manager_register_uri_scheme_as_secure(security, "rbx-external");
		gtkInitialized = true;
	}

	m_engine->plug = gtk_plug_new(static_cast<Window>(parent));
	m_engine->webview = webview_create(0, m_engine->plug);
	if (m_engine->webview == nullptr) {
		gtk_widget_destroy(m_engine->plug);
		m_engine.reset();
		return false;
	}

	m_engine->view =
		WEBKIT_WEB_VIEW(webview_get_native_handle(m_engine->webview, WEBVIEW_NATIVE_HANDLE_KIND_BROWSER_CONTROLLER));
	Engine::views()[m_engine->view] = this;

	GdkRGBA white = {1.0, 1.0, 1.0, 1.0};
	webkit_web_view_set_background_color(m_engine->view, &white);
	webkit_settings_set_hardware_acceleration_policy(
		webkit_web_view_get_settings(m_engine->view), WEBKIT_HARDWARE_ACCELERATION_POLICY_NEVER
	);

	std::string script = bridgeInitScript();
	webview_init(m_engine->webview, script.c_str());
	setScriptsEnabled(m_scriptsEnabled);

	g_signal_connect(m_engine->view, "decide-policy", G_CALLBACK(Engine::decidePolicy), nullptr);
	g_signal_connect(m_engine->view, "load-changed", G_CALLBACK(Engine::loadChanged), nullptr);
	g_signal_connect(m_engine->view, "notify::title", G_CALLBACK(Engine::titleChanged), nullptr);
	g_signal_connect(m_engine->view, "close", G_CALLBACK(Engine::closeRequested), nullptr);
	g_signal_connect(
		webkit_web_view_get_back_forward_list(m_engine->view),
		"changed",
		G_CALLBACK(Engine::historyChanged),
		m_engine->view
	);

	gtk_widget_show_all(m_engine->plug);
	m_engine->plugWindow = GDK_WINDOW_XID(gtk_widget_get_window(m_engine->plug));
	setBounds(x, y, width, height);
	XMapWindow(gdkDisplay(), m_engine->plugWindow);
	XFlush(gdkDisplay());
#endif

	m_ready = true;

	if (!m_pendingHtml.empty()) {
		setHtml(std::exchange(m_pendingHtml, {}));
	}
	else if (!m_pendingUrl.empty()) {
		navigate(std::exchange(m_pendingUrl, {}));
	}
	return true;
}

void WebBrowser::navigate(const std::string& url, const std::string& targetFrameName)
{
	if (targetFrameName == "_blank") {
		openExternal(url);
		return;
	}

	if (!m_ready) {
		m_pendingUrl = url;
		return;
	}
#ifdef __EMSCRIPTEN__
	bool cancel = false;
	m_host.OnBeforeNavigate2(url, std::string(), &cancel);
	if (!cancel) {
		m_busy = true;
		rbxBrowserNavigate(m_engine->id, strdup(url.c_str()));
	}
#else
	webview_navigate(m_engine->webview, url.c_str());
#endif
}

void WebBrowser::setHtml(const std::string& html)
{
	if (!m_ready) {
		m_pendingHtml = html;
		return;
	}
#ifdef __EMSCRIPTEN__
	rbxBrowserSetHtml(m_engine->id, strdup(html.c_str()));
#else
	webview_set_html(m_engine->webview, html.c_str());
#endif
}

void WebBrowser::executeScript(const std::string& script)
{
	if (m_ready) {
#ifdef __EMSCRIPTEN__
		rbxBrowserExecuteScript(m_engine->id, strdup(script.c_str()));
#else
		webview_eval(m_engine->webview, script.c_str());
#endif
	}
}

void WebBrowser::goBack()
{
#ifdef _WIN32
	if (m_engine && m_engine->core) {
		m_engine->core->GoBack();
	}
#elif defined(__EMSCRIPTEN__)
	if (m_engine) {
		rbxBrowserTraverse(m_engine->id, -1);
	}
#else
	if (m_engine && m_engine->view) {
		webkit_web_view_go_back(m_engine->view);
	}
#endif
}

void WebBrowser::goForward()
{
#ifdef _WIN32
	if (m_engine && m_engine->core) {
		m_engine->core->GoForward();
	}
#elif defined(__EMSCRIPTEN__)
	if (m_engine) {
		rbxBrowserTraverse(m_engine->id, 1);
	}
#else
	if (m_engine && m_engine->view) {
		webkit_web_view_go_forward(m_engine->view);
	}
#endif
}

void WebBrowser::refresh()
{
#ifdef _WIN32
	if (m_engine && m_engine->core) {
		m_engine->core->Reload();
	}
#elif defined(__EMSCRIPTEN__)
	if (m_engine) {
		rbxBrowserRefresh(m_engine->id);
	}
#else
	if (m_engine && m_engine->view) {
		webkit_web_view_reload(m_engine->view);
	}
#endif
}

void WebBrowser::stop()
{
#ifdef _WIN32
	if (m_engine && m_engine->core) {
		m_engine->core->Stop();
	}
#elif defined(__EMSCRIPTEN__)
	if (m_engine) {
		rbxBrowserStop(m_engine->id);
	}
#else
	if (m_engine && m_engine->view) {
		webkit_web_view_stop_loading(m_engine->view);
	}
#endif
}
