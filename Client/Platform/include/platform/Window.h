#ifndef PLATFORM_WINDOW_H
#define PLATFORM_WINDOW_H

#include "gpu/Device.h"

#include <cstddef>
#include <cstdint>
#include <span>
#ifdef __EMSCRIPTEN__
#include <vector>
#endif

struct SDL_Cursor;
struct SDL_Window;
union SDL_Event;

namespace RBX::Platform {

class Video;

enum class Button : uint8_t
{
	Left,
	Right,
	Other,
};

struct Event
{
	enum class Type : uint8_t
	{
		KeyDown,
		KeyUp,
		ButtonDown,
		ButtonUp,
		Motion,
		Wheel,
		FocusGained,
		FocusLost,
		Resized,
		Exposed,
		CloseRequested,
		TextInput,
		TextEditing,
	};

	Type type;
	Button button = Button::Other;
	uint32_t scancode = 0;
	uint32_t key = 0;
	float x = 0.0f;
	float y = 0.0f;
	float deltaX = 0.0f;
	float deltaY = 0.0f;
	const char* text = nullptr;
	int32_t editStart = 0;
	int32_t editLength = 0;
	bool repeat = false;
};

class Listener
{
public:
	virtual void onEvent(const Event& event) = 0;

protected:
	~Listener() = default;
};

class Cursor
{
public:
	Cursor(std::span<const std::byte> pixels, int width, int height, int hotX, int hotY);
	Cursor(const Cursor&) = delete;
	Cursor& operator=(const Cursor&) = delete;
	~Cursor();

private:
	friend class Window;

	SDL_Cursor* cursor = nullptr;
#ifdef __EMSCRIPTEN__
	std::vector<std::byte> pixels;
	int width;
	int height;
	int hotX;
	int hotY;
#endif
};

enum class WindowStyle : uint8_t
{
	View,
	Dialog,
	Utility,
};

class Window
{
public:
	explicit Window(Video& video, WindowStyle style = WindowStyle::View);
	Window(const Window&) = delete;
	Window& operator=(const Window&) = delete;
	~Window();

	uint64_t handle() const;
	int width() const;
	int height() const;
	bool focused() const;
	float pixelDensity() const;
	bool hovered() const { return hover; }

	void setListener(Listener* listener) { this->listener = listener; }

	void show();
	void raise();
	void setFocusable(bool focusable);
	void setTitle(const char* title);
	void setIcon(std::span<const std::byte> pixels, int width, int height);
	bool usableDisplaySize(int& width, int& height) const;
	void setSize(int width, int height);
	void setPosition(int x, int y);
	void position(int& x, int& y) const;
	void size(int& width, int& height) const;
	bool bordersSize(int& top, int& left, int& bottom, int& right) const;
	void center();
	void setParent(Window* parent);
	void setModal(bool modal);
	void setMaximumSize(int width, int height);
	bool fullscreen() const;
	bool setFullscreen(bool fullscreen, int width, int height);
	bool minimized() const;
	bool maximized() const;
	void maximize();
	bool atScreenOrigin() const;
	void setTextInput(bool enabled);
	bool pinMouse(float x, float y);
	void unpinMouse();
	void warpMouse(float x, float y);
	void setCursor(const Cursor* cursor);
	void setTextCursor(bool text);

	Gpu::Swapchain swapchain();

private:
	friend class Video;

	static Window* from(SDL_Window* window);

	void applyCursor();
#ifdef __EMSCRIPTEN__
	static void frameEvent(int id, int kind, int width, int height);
	static void fullscreenLost(Window* window);
	static void viewResized(Window* window, int width, int height);

	void drawCursor(bool image);
	void placeFrame();
#endif
	void dispatch(const SDL_Event& source);

	Video& video;
	SDL_Window* window;
	Listener* listener = nullptr;
	const Cursor* cursor = nullptr;
	SDL_Cursor* textCursor = nullptr;
	bool text = false;
	uint64_t surface = 0;
	Gpu::Swapchain swapchainHandle;
	bool hover = false;
#ifdef __EMSCRIPTEN__
	bool pinned = false;
	bool locked = false;
	float pinX = 0.0f;
	float pinY = 0.0f;
	int frame = 0;
	Window* frameParent = nullptr;
	int frameX = 0;
	int frameY = 0;
	int frameWidth = 0;
	int frameHeight = 0;
	bool frameShown = false;
	bool frameModal = false;
#endif
};

} // namespace RBX::Platform

#endif // PLATFORM_WINDOW_H
