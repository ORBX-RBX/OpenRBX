#include "platform/Window.h"

#include "platform/Video.h"

#include <SDL3/SDL_error.h>
#include <SDL3/SDL_events.h>
#include <SDL3/SDL_keyboard.h>
#include <SDL3/SDL_mouse.h>
#include <SDL3/SDL_properties.h>
#include <SDL3/SDL_rect.h>
#include <SDL3/SDL_surface.h>
#include <SDL3/SDL_video.h>
#ifndef __EMSCRIPTEN__
#include <SDL3/SDL_vulkan.h>
#endif
#include <bit>
#include <cmath>
#include <stdexcept>
#include <string>
#include <string_view>

#ifdef _WIN32
#include <windows.h>
#endif

#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#include <emscripten/html5.h>
#include <emscripten/proxying.h>
#include <map>
#include <pthread.h>
#include <webgpu/webgpu.h>

extern "C"
{
	void rbxFrameCreate(
		int id, bool resizable, int titleHeight, void (*event)(int id, int kind, int width, int height)
	);
	void rbxFrameDestroy(int id);
	void rbxFrameBounds(int id, int x, int y, int width, int height);
	void rbxFrameShow(int id, bool modal);
	void rbxFrameTitle(int id, const char* title);
	void rbxCursorDraw(
		const char* selector, const std::byte* pixels, int width, int height, double x, double y, bool locked
	);
	void rbxCursorText(const char* selector, double x, double y);
	void rbxCursorHide(const char* selector);
	bool rbxPointerPin(const char* selector, bool pinned);
	void rbxViewAttach(
		const char* selector,
		void (*resized)(RBX::Platform::Window* window, int width, int height),
		RBX::Platform::Window* window
	);
	void rbxViewDetach();
	bool rbxScreenEnter(void (*lost)(RBX::Platform::Window* window), RBX::Platform::Window* window);
	void rbxScreenLeave();
}
#endif

namespace RBX::Platform {

namespace {

const char ownerProperty[] = "RBX.Platform.Window";

Button toButton(Uint8 button)
{
	switch (button) {
	case SDL_BUTTON_LEFT:
		return Button::Left;
	case SDL_BUTTON_RIGHT:
		return Button::Right;
	default:
		return Button::Other;
	}
}

#ifdef __EMSCRIPTEN__
const int frameTitleHeight = 24;

enum FrameEvent
{
	FrameClosed,
	FrameResized,
	FrameFocused,
};

pthread_t windowThread;
Window* viewWindow = nullptr;
Window* fullscreenWindow = nullptr;

std::map<int, Window*>& frames()
{
	static std::map<int, Window*> frames;
	return frames;
}

emscripten::ProxyingQueue& frameQueue()
{
	static emscripten::ProxyingQueue queue;
	return queue;
}

const char* canvasSelector(SDL_Window* window)
{
	return SDL_GetStringProperty(SDL_GetWindowProperties(window), SDL_PROP_WINDOW_EMSCRIPTEN_CANVAS_ID_STRING, nullptr);
}
#endif

} // namespace

Cursor::Cursor(std::span<const std::byte> pixels, int width, int height, int hotX, int hotY)
#ifdef __EMSCRIPTEN__
	: pixels(pixels.begin(), pixels.end()), width(width), height(height), hotX(hotX), hotY(hotY)
#endif
{
	SDL_Surface* image =
		SDL_CreateSurfaceFrom(width, height, SDL_PIXELFORMAT_RGBA32, const_cast<std::byte*>(pixels.data()), width * 4);
	if (image) {
		cursor = SDL_CreateColorCursor(image, hotX, hotY);
		SDL_DestroySurface(image);
	}
}

Cursor::~Cursor()
{
	SDL_DestroyCursor(cursor);
}

Window::Window(Video& video, WindowStyle style) : video(video)
{
#ifdef __EMSCRIPTEN__
	windowThread = pthread_self();
	if (style != WindowStyle::View) {
		static int lastFrame = 0;
		window = nullptr;
		frame = ++lastFrame;
		frames()[frame] = this;
		rbxFrameCreate(frame, style == WindowStyle::Utility, frameTitleHeight, frameEvent);
		return;
	}

	SDL_WindowFlags flags = SDL_WINDOW_HIDDEN;
#else
	SDL_WindowFlags flags = SDL_WINDOW_HIDDEN | SDL_WINDOW_HIGH_PIXEL_DENSITY;
	switch (style) {
	case WindowStyle::View:
		flags |= SDL_WINDOW_RESIZABLE | SDL_WINDOW_VULKAN;
		if (video.windowMode() == WindowMode::Embedded) {
			flags |= SDL_WINDOW_BORDERLESS;
		}
		break;
	case WindowStyle::Dialog:
		break;
	case WindowStyle::Utility:
		flags |= SDL_WINDOW_RESIZABLE;
		if (std::string_view(SDL_GetCurrentVideoDriver()) != "x11") {
			flags |= SDL_WINDOW_UTILITY;
		}
		break;
	}
#endif

	window = SDL_CreateWindow("", 640, 480, flags);
	if (!window) {
		throw std::runtime_error(std::string("SDL_CreateWindow: ") + SDL_GetError());
	}

	SDL_SetPointerProperty(SDL_GetWindowProperties(window), ownerProperty, this);
#ifdef __EMSCRIPTEN__
	viewWindow = this;
	rbxViewAttach(canvasSelector(window), viewResized, this);
#endif
}

Window::~Window()
{
#ifdef __EMSCRIPTEN__
	if (frame) {
		frames().erase(frame);
		rbxFrameDestroy(frame);
		return;
	}
	if (fullscreenWindow == this) {
		fullscreenWindow = nullptr;
		rbxScreenLeave();
	}
	viewWindow = nullptr;
	rbxViewDetach();
#endif

	Gpu::Device* device = video.loadedDevice();
	if (swapchainHandle) {
		device->destroy(swapchainHandle);
	}
	if (surface) {
#ifdef __EMSCRIPTEN__
		wgpuSurfaceRelease(reinterpret_cast<WGPUSurface>(static_cast<uintptr_t>(surface)));
#else
		SDL_Vulkan_DestroySurface(
			static_cast<VkInstance>(device->presentationInstance()), std::bit_cast<VkSurfaceKHR>(surface), nullptr
		);
#endif
	}
	SDL_DestroyCursor(textCursor);
	SDL_DestroyWindow(window);
}

Window* Window::from(SDL_Window* window)
{
	if (!window) {
		return nullptr;
	}
	return static_cast<Window*>(SDL_GetPointerProperty(SDL_GetWindowProperties(window), ownerProperty, nullptr));
}

uint64_t Window::handle() const
{
#ifdef __EMSCRIPTEN__
	return frame;
#else
	SDL_PropertiesID properties = SDL_GetWindowProperties(window);
	if (void* native = SDL_GetPointerProperty(properties, SDL_PROP_WINDOW_WIN32_HWND_POINTER, nullptr)) {
		return reinterpret_cast<uintptr_t>(native);
	}
	return static_cast<uint64_t>(SDL_GetNumberProperty(properties, SDL_PROP_WINDOW_X11_WINDOW_NUMBER, 0));
#endif
}

int Window::width() const
{
#ifdef __EMSCRIPTEN__
	if (frame) {
		return static_cast<int>(std::lround(frameWidth * emscripten_get_device_pixel_ratio()));
	}
#endif

	int width = 0;
	SDL_GetWindowSizeInPixels(window, &width, nullptr);
	return width;
}

int Window::height() const
{
#ifdef __EMSCRIPTEN__
	if (frame) {
		return static_cast<int>(std::lround(frameHeight * emscripten_get_device_pixel_ratio()));
	}
#endif

	int height = 0;
	SDL_GetWindowSizeInPixels(window, nullptr, &height);
	return height;
}

bool Window::focused() const
{
	return SDL_GetKeyboardFocus() == window;
}

float Window::pixelDensity() const
{
#ifdef __EMSCRIPTEN__
	return static_cast<float>(emscripten_get_device_pixel_ratio());
#else
	return SDL_GetWindowPixelDensity(window);
#endif
}

void Window::show()
{
#ifdef __EMSCRIPTEN__
	if (frame) {
		frameShown = true;
		rbxFrameShow(frame, frameModal);
		frameEvent(frame, FrameFocused, 0, 0);
		return;
	}
#endif

	SDL_ShowWindow(window);
}

void Window::raise()
{
	SDL_RaiseWindow(window);
#ifdef _WIN32
	HWND native = reinterpret_cast<HWND>(handle());
	if (GetForegroundWindow() == native && GetFocus() != native) {
		SetFocus(native);
	}
#endif
}

void Window::setFocusable(bool focusable)
{
	SDL_SetWindowFocusable(window, focusable);
}

void Window::setTitle(const char* title)
{
#ifdef __EMSCRIPTEN__
	if (frame) {
		rbxFrameTitle(frame, title);
		return;
	}
#endif

	SDL_SetWindowTitle(window, title);
}

void Window::setIcon(std::span<const std::byte> pixels, int width, int height)
{
	SDL_Surface* image =
		SDL_CreateSurfaceFrom(width, height, SDL_PIXELFORMAT_RGBA32, const_cast<std::byte*>(pixels.data()), width * 4);
	if (image) {
		SDL_SetWindowIcon(window, image);
		SDL_DestroySurface(image);
	}
}

bool Window::usableDisplaySize(int& width, int& height) const
{
	SDL_Rect bounds;
	if (!SDL_GetDisplayUsableBounds(SDL_GetDisplayForWindow(window), &bounds)) {
		return false;
	}
	width = bounds.w;
	height = bounds.h;
	return true;
}

void Window::setSize(int width, int height)
{
#ifdef __EMSCRIPTEN__
	if (frame) {
		frameWidth = width;
		frameHeight = height;
		placeFrame();
	}
#else
	SDL_SetWindowSize(window, width, height);
#endif
}

void Window::setPosition(int x, int y)
{
#ifdef __EMSCRIPTEN__
	if (frame) {
		frameX = x;
		frameY = y;
		placeFrame();
		return;
	}
#endif

	SDL_SetWindowPosition(window, x, y);
}

void Window::position(int& x, int& y) const
{
#ifdef __EMSCRIPTEN__
	if (frame) {
		x = frameX;
		y = frameY;
		return;
	}
#endif

	SDL_GetWindowPosition(window, &x, &y);
}

void Window::size(int& width, int& height) const
{
#ifdef __EMSCRIPTEN__
	if (frame) {
		width = frameWidth;
		height = frameHeight;
		return;
	}
#endif

	SDL_GetWindowSize(window, &width, &height);
#ifdef __EMSCRIPTEN__
	const float scale = pixelDensity();
	width = static_cast<int>(std::lround(width / scale));
	height = static_cast<int>(std::lround(height / scale));
#endif
}

bool Window::bordersSize(int& top, int& left, int& bottom, int& right) const
{
#ifdef __EMSCRIPTEN__
	if (frame) {
		top = frameTitleHeight;
		left = 0;
		bottom = 0;
		right = 0;
		return true;
	}
#endif

	return SDL_GetWindowBordersSize(window, &top, &left, &bottom, &right);
}

void Window::setParent(Window* parent)
{
#ifdef __EMSCRIPTEN__
	if (frame) {
		frameParent = parent;
		return;
	}
#endif

	SDL_SetWindowParent(window, parent ? parent->window : nullptr);
}

void Window::setModal(bool modal)
{
#ifdef __EMSCRIPTEN__
	if (frame) {
		frameModal = modal;
		if (frameShown) {
			rbxFrameShow(frame, frameModal);
		}
		return;
	}
#endif

	SDL_SetWindowModal(window, modal);
}

void Window::center()
{
	SDL_SetWindowPosition(window, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);
}

void Window::setMaximumSize(int width, int height)
{
#ifndef __EMSCRIPTEN__
	SDL_SetWindowMaximumSize(window, width, height);
#endif
}

bool Window::fullscreen() const
{
#ifdef __EMSCRIPTEN__
	return fullscreenWindow == this;
#else
	return (SDL_GetWindowFlags(window) & SDL_WINDOW_FULLSCREEN) != 0;
#endif
}

bool Window::setFullscreen(bool fullscreen, int width, int height)
{
#ifdef __EMSCRIPTEN__
	if (fullscreen) {
		if (!rbxScreenEnter(fullscreenLost, this)) {
			return false;
		}
		fullscreenWindow = this;
	}
	else {
		fullscreenWindow = nullptr;
		rbxScreenLeave();
	}
	return true;
#else
	if (fullscreen) {
		if (width > 0 && height > 0) {
			SDL_DisplayMode mode;
			if (!SDL_GetClosestFullscreenDisplayMode(SDL_GetDisplayForWindow(window), width, height, 0.0f, false, &mode) ||
				!SDL_SetWindowFullscreenMode(window, &mode)) {
				return false;
			}
		}
		else {
			if (!SDL_SetWindowFullscreenMode(window, nullptr)) {
				return false;
			}
		}
	}
	return SDL_SetWindowFullscreen(window, fullscreen);
#endif
}

bool Window::minimized() const
{
	return (SDL_GetWindowFlags(window) & SDL_WINDOW_MINIMIZED) != 0;
}

bool Window::maximized() const
{
	return (SDL_GetWindowFlags(window) & SDL_WINDOW_MAXIMIZED) != 0;
}

void Window::maximize()
{
	SDL_MaximizeWindow(window);
}

bool Window::atScreenOrigin() const
{
	int x = 0;
	int y = 0;
	SDL_GetWindowPosition(window, &x, &y);
	return x == 0 && y == 0;
}

void Window::setTextInput(bool enabled)
{
	if (enabled) {
		SDL_StartTextInput(window);
	}
	else {
		SDL_StopTextInput(window);
	}
}

bool Window::pinMouse(float x, float y)
{
#ifdef __EMSCRIPTEN__
	if (!pinned) {
		if (!focused()) {
			return false;
		}
		pinned = true;
		locked = false;
		pinX = x;
		pinY = y;
		SDL_HideCursor();
		rbxPointerPin(canvasSelector(window), true);
		drawCursor(true);
		SDL_FlushEvent(SDL_EVENT_MOUSE_MOTION);
	}
	else if (pinX != x || pinY != y) {
		pinX = x;
		pinY = y;
		drawCursor(false);
	}
	return true;
#else
	const float scale = SDL_GetWindowPixelDensity(window);
	const SDL_Rect pin = {static_cast<int>(std::floor(x / scale)), static_cast<int>(std::floor(y / scale)), 1, 1};

	if (SDL_GetWindowRelativeMouseMode(window)) {
		const SDL_Rect* pinned = SDL_GetWindowMouseRect(window);
		return (pinned && SDL_RectsEqual(pinned, &pin)) || SDL_SetWindowMouseRect(window, &pin);
	}
	if (!focused() || !SDL_SetWindowMouseRect(window, &pin)) {
		return false;
	}

	const bool applied = SDL_SetWindowRelativeMouseMode(window, true);
	if (!applied) {
		SDL_SetWindowMouseRect(window, nullptr);
	}
	SDL_FlushEvent(SDL_EVENT_MOUSE_MOTION);
	return applied;
#endif
}

void Window::unpinMouse()
{
#ifdef __EMSCRIPTEN__
	if (pinned) {
		pinned = false;
		locked = rbxPointerPin(canvasSelector(window), false);
		SDL_ShowCursor();
		if (locked) {
			warpMouse(pinX, pinY);
		}
		else {
			rbxCursorHide(canvasSelector(window));
		}
	}
#else
	SDL_SetWindowRelativeMouseMode(window, false);
	SDL_SetWindowMouseRect(window, nullptr);
#endif
	SDL_FlushEvent(SDL_EVENT_MOUSE_MOTION);
}

void Window::warpMouse(float x, float y)
{
	const float scale = SDL_GetWindowPixelDensity(window);
	SDL_WarpMouseInWindow(window, x / scale, y / scale);
#ifdef __EMSCRIPTEN__
	if (locked && !pinned) {
		drawCursor(false);
	}
#endif
}

void Window::applyCursor()
{
	if (text) {
		SDL_SetCursor(textCursor);
	}
	else {
		SDL_SetCursor(cursor && cursor->cursor ? cursor->cursor : SDL_GetDefaultCursor());
	}
}

void Window::setCursor(const Cursor* cursor)
{
	this->cursor = cursor;
	if (hover) {
		applyCursor();
	}
#ifdef __EMSCRIPTEN__
	if (pinned || locked) {
		drawCursor(true);
	}
#endif
}

void Window::setTextCursor(bool text)
{
	if (this->text == text) {
		return;
	}
	this->text = text;
	if (text && !textCursor) {
		textCursor = SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_TEXT);
	}
	if (hover) {
		applyCursor();
	}
#ifdef __EMSCRIPTEN__
	if (locked) {
		drawCursor(true);
	}
#endif
}

#ifdef __EMSCRIPTEN__
void Window::frameEvent(int id, int kind, int width, int height)
{
	frameQueue().proxyAsync(windowThread, [id, kind, width, height] {
		auto found = frames().find(id);
		if (found == frames().end()) {
			return;
		}

		Window& window = *found->second;
		Event event;
		switch (kind) {
		case FrameClosed:
			event.type = Event::Type::CloseRequested;
			break;
		case FrameResized:
			if (window.frameWidth == width && window.frameHeight == height) {
				return;
			}
			window.frameWidth = width;
			window.frameHeight = height;
			event.type = Event::Type::Resized;
			break;
		default:
			event.type = Event::Type::FocusGained;
			break;
		}
		if (window.listener) {
			window.listener->onEvent(event);
		}
	});
}

void Window::fullscreenLost(Window* window)
{
	frameQueue().proxyAsync(windowThread, [window] {
		if (fullscreenWindow == window) {
			fullscreenWindow = nullptr;
		}
	});
}

void Window::viewResized(Window* window, int width, int height)
{
	frameQueue().proxyAsync(windowThread, [window, width, height] {
		if (viewWindow == window) {
			SDL_SetWindowSize(window->window, width, height);
		}
	});
}

void Window::placeFrame()
{
	int originX = 0;
	int originY = 0;
	if (frameParent) {
		frameParent->position(originX, originY);
	}
	rbxFrameBounds(frame, frameX - originX, frameY - originY, frameWidth, frameHeight);
}

void Window::drawCursor(bool image)
{
	const char* selector = canvasSelector(window);
	const float scale = pixelDensity();
	float x = pinX;
	float y = pinY;
	if (!pinned) {
		SDL_GetMouseState(&x, &y);
	}
	x /= scale;
	y /= scale;
	if (!pinned && text) {
		rbxCursorText(selector, x, y);
		return;
	}
	if (!cursor) {
		rbxCursorHide(selector);
		return;
	}

	rbxCursorDraw(
		selector,
		image ? cursor->pixels.data() : nullptr,
		cursor->width,
		cursor->height,
		x - cursor->hotX,
		y - cursor->hotY,
		!pinned
	);
}
#endif

Gpu::Swapchain Window::swapchain()
{
	if (!swapchainHandle) {
		Gpu::Device& device = video.device();

		if (!surface) {
#ifdef __EMSCRIPTEN__
			WGPUEmscriptenSurfaceSourceCanvasHTMLSelector source =
				WGPU_EMSCRIPTEN_SURFACE_SOURCE_CANVAS_HTML_SELECTOR_INIT;
			source.selector = {canvasSelector(window), WGPU_STRLEN};
			WGPUSurfaceDescriptor description = WGPU_SURFACE_DESCRIPTOR_INIT;
			description.nextInChain = &source.chain;
			WGPUSurface created =
				wgpuInstanceCreateSurface(static_cast<WGPUInstance>(device.presentationInstance()), &description);
			if (!created) {
				throw std::runtime_error("wgpuInstanceCreateSurface failed");
			}
			surface = reinterpret_cast<uintptr_t>(created);
#else
			VkSurfaceKHR created;
			if (!SDL_Vulkan_CreateSurface(
					window, static_cast<VkInstance>(device.presentationInstance()), nullptr, &created
				)) {
				throw std::runtime_error(std::string("SDL_Vulkan_CreateSurface: ") + SDL_GetError());
			}
			surface = std::bit_cast<uint64_t>(created);
#endif
		}

		swapchainHandle = device.createSwapchain(surface);
	}

	return swapchainHandle;
}

void Window::dispatch(const SDL_Event& source)
{
	const float scale = SDL_GetWindowPixelDensity(window);
	Event event;

	switch (source.type) {
	case SDL_EVENT_KEY_DOWN:
	case SDL_EVENT_KEY_UP:
		event.type = source.key.down ? Event::Type::KeyDown : Event::Type::KeyUp;
		event.scancode = source.key.scancode;
		event.key = source.key.key;
		event.repeat = source.key.repeat;
		break;
	case SDL_EVENT_MOUSE_BUTTON_DOWN:
	case SDL_EVENT_MOUSE_BUTTON_UP:
		event.type = source.button.down ? Event::Type::ButtonDown : Event::Type::ButtonUp;
		event.button = toButton(source.button.button);
		event.x = source.button.x * scale;
		event.y = source.button.y * scale;
		break;
	case SDL_EVENT_MOUSE_MOTION:
		event.type = Event::Type::Motion;
		event.x = source.motion.x * scale;
		event.y = source.motion.y * scale;
		event.deltaX = source.motion.xrel * scale;
		event.deltaY = source.motion.yrel * scale;
#ifdef __EMSCRIPTEN__
		if (locked && !pinned) {
			drawCursor(false);
		}
#endif
		break;
	case SDL_EVENT_MOUSE_WHEEL:
		event.type = Event::Type::Wheel;
		event.x = source.wheel.mouse_x * scale;
		event.y = source.wheel.mouse_y * scale;
		event.deltaY = source.wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -source.wheel.y : source.wheel.y;
		break;
	case SDL_EVENT_WINDOW_MOUSE_ENTER:
		hover = true;
		applyCursor();
		return;
	case SDL_EVENT_WINDOW_MOUSE_LEAVE:
		hover = false;
		return;
	case SDL_EVENT_WINDOW_FOCUS_GAINED:
		event.type = Event::Type::FocusGained;
		break;
	case SDL_EVENT_WINDOW_FOCUS_LOST:
		event.type = Event::Type::FocusLost;
		break;
	case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
		event.type = Event::Type::Resized;
		break;
	case SDL_EVENT_WINDOW_EXPOSED:
		event.type = Event::Type::Exposed;
		break;
	case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
		event.type = Event::Type::CloseRequested;
		break;
	case SDL_EVENT_TEXT_INPUT:
		event.type = Event::Type::TextInput;
		event.text = source.text.text;
		break;
	case SDL_EVENT_TEXT_EDITING:
		event.type = Event::Type::TextEditing;
		event.text = source.edit.text;
		event.editStart = source.edit.start;
		event.editLength = source.edit.length;
		break;
	default:
		return;
	}

	if (listener) {
		listener->onEvent(event);
	}
}

} // namespace RBX::Platform
