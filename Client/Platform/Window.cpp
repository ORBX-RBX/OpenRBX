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
#include <SDL3/SDL_vulkan.h>
#include <bit>
#include <cmath>
#include <stdexcept>
#include <string>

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

} // namespace

Cursor::Cursor(std::span<const std::byte> pixels, int width, int height, int hotX, int hotY)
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

Window::Window(Video& video) : video(video)
{
	const SDL_WindowFlags flags = SDL_WINDOW_HIDDEN | SDL_WINDOW_BORDERLESS | SDL_WINDOW_RESIZABLE |
								  SDL_WINDOW_HIGH_PIXEL_DENSITY | SDL_WINDOW_VULKAN;

	window = SDL_CreateWindow("", 640, 480, flags);
	if (!window) {
		throw std::runtime_error(std::string("SDL_CreateWindow: ") + SDL_GetError());
	}

	SDL_SetPointerProperty(SDL_GetWindowProperties(window), ownerProperty, this);
}

Window::~Window()
{
	Gpu::Device* device = video.loadedDevice();
	if (swapchainHandle) {
		device->destroy(swapchainHandle);
	}
	if (surface) {
		SDL_Vulkan_DestroySurface(
			static_cast<VkInstance>(device->presentationInstance()), std::bit_cast<VkSurfaceKHR>(surface), nullptr
		);
	}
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
	SDL_PropertiesID properties = SDL_GetWindowProperties(window);
	if (void* native = SDL_GetPointerProperty(properties, SDL_PROP_WINDOW_WIN32_HWND_POINTER, nullptr)) {
		return reinterpret_cast<uintptr_t>(native);
	}
	return static_cast<uint64_t>(SDL_GetNumberProperty(properties, SDL_PROP_WINDOW_X11_WINDOW_NUMBER, 0));
}

int Window::width() const
{
	int width = 0;
	SDL_GetWindowSizeInPixels(window, &width, nullptr);
	return width;
}

int Window::height() const
{
	int height = 0;
	SDL_GetWindowSizeInPixels(window, nullptr, &height);
	return height;
}

bool Window::focused() const
{
	return SDL_GetKeyboardFocus() == window;
}

void Window::show()
{
	SDL_ShowWindow(window);
}

void Window::raise()
{
	SDL_RaiseWindow(window);
}

void Window::setFocusable(bool focusable)
{
	SDL_SetWindowFocusable(window, focusable);
}

bool Window::pinMouse(float x, float y)
{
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
}

void Window::unpinMouse()
{
	SDL_SetWindowRelativeMouseMode(window, false);
	SDL_SetWindowMouseRect(window, nullptr);
	SDL_FlushEvent(SDL_EVENT_MOUSE_MOTION);
}

void Window::warpMouse(float x, float y)
{
	const float scale = SDL_GetWindowPixelDensity(window);
	SDL_WarpMouseInWindow(window, x / scale, y / scale);
}

void Window::applyCursor()
{
	SDL_SetCursor(cursor && cursor->cursor ? cursor->cursor : SDL_GetDefaultCursor());
}

void Window::setCursor(const Cursor* cursor)
{
	this->cursor = cursor;
	if (hover) {
		applyCursor();
	}
}

Gpu::Swapchain Window::swapchain()
{
	if (!swapchainHandle) {
		Gpu::Device& device = video.device();

		if (!surface) {
			VkSurfaceKHR created;
			if (!SDL_Vulkan_CreateSurface(
					window, static_cast<VkInstance>(device.presentationInstance()), nullptr, &created
				)) {
				throw std::runtime_error(std::string("SDL_Vulkan_CreateSurface: ") + SDL_GetError());
			}
			surface = std::bit_cast<uint64_t>(created);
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
		if (source.key.repeat) {
			return;
		}
		event.type = source.key.down ? Event::Type::KeyDown : Event::Type::KeyUp;
		event.scancode = source.key.scancode;
		event.key = source.key.key;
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
	default:
		return;
	}

	if (listener) {
		listener->onEvent(event);
	}
}

} // namespace RBX::Platform
