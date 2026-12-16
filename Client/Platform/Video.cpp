#include "platform/Video.h"

#include "platform/Window.h"

#include <SDL3/SDL_error.h>
#include <SDL3/SDL_events.h>
#include <SDL3/SDL_hints.h>
#include <SDL3/SDL_init.h>
#ifndef __EMSCRIPTEN__
#include <SDL3/SDL_vulkan.h>
#endif
#include <iterator>
#include <span>
#include <stdexcept>
#include <string>
#include <utility>

#ifdef __EMSCRIPTEN__
#include <atomic>
#include <emscripten/eventloop.h>
#include <emscripten/html5.h>
#include <emscripten/proxying.h>
#include <pthread.h>
#endif

namespace RBX::Platform {

#ifdef __EMSCRIPTEN__
namespace {

struct Deferred
{
	std::function<void()> function;
	pthread_t thread;
	int timer = 0;
	int frame = 0;
	bool presented = false;
	std::atomic<bool> waking = false;
};

Deferred deferred;

void resume()
{
	if (!deferred.function) {
		return;
	}

	emscripten_clear_timeout(deferred.timer);
	if (deferred.presented) {
		emscripten_cancel_animation_frame(deferred.frame);
	}
	std::function<void()> function = std::exchange(deferred.function, nullptr);
	function();
}

void timerElapsed(void*)
{
	resume();
}

bool frameArrived(double, void*)
{
	resume();
	return false;
}

void wakeRequested(void*)
{
	deferred.waking = false;
	if (!deferred.presented) {
		resume();
	}
}

bool SDLCALL eventAdded(void*, SDL_Event*)
{
	if (!deferred.waking.exchange(true)) {
		emscripten_proxy_async(emscripten_proxy_get_system_queue(), deferred.thread, wakeRequested, nullptr);
	}
	return true;
}

} // namespace
#endif

Video::Video(WindowMode mode) : mode(mode)
{
	SDL_SetHint(SDL_HINT_WINDOWS_ENABLE_MESSAGELOOP, mode == WindowMode::Embedded ? "0" : "1");
	if (mode == WindowMode::TopLevel) {
		SDL_SetHint(SDL_HINT_WINDOWS_INTRESOURCE_ICON, "1");
		SDL_SetHint(SDL_HINT_WINDOWS_INTRESOURCE_ICON_SMALL, "1");
	}
	SDL_SetHint(SDL_HINT_NO_SIGNAL_HANDLERS, "1");
	SDL_SetHint(SDL_HINT_QUIT_ON_LAST_WINDOW_CLOSE, "0");
	SDL_SetHint(SDL_HINT_VIDEO_ALLOW_SCREENSAVER, "1");
	SDL_SetHint(SDL_HINT_MOUSE_FOCUS_CLICKTHROUGH, "1");
	SDL_SetHint(SDL_HINT_MOUSE_RELATIVE_MODE_CENTER, "0");
	SDL_SetHint(SDL_HINT_MOUSE_RELATIVE_CURSOR_VISIBLE, "1");
	SDL_SetHint(SDL_HINT_MOUSE_EMULATE_WARP_WITH_RELATIVE, "0");
	SDL_SetHint(SDL_HINT_MOUSE_RELATIVE_SYSTEM_SCALE, "1");
	SDL_SetHint(SDL_HINT_IME_IMPLEMENTED_UI, "composition");

	if (!SDL_InitSubSystem(SDL_INIT_VIDEO)) {
		throw std::runtime_error(std::string("SDL_InitSubSystem: ") + SDL_GetError());
	}

	SDL_SetEventEnabled(SDL_EVENT_DROP_FILE, false);
	SDL_SetEventEnabled(SDL_EVENT_DROP_TEXT, false);
#ifdef __EMSCRIPTEN__
	deferred.thread = pthread_self();
	SDL_AddEventWatch(eventAdded, nullptr);
#endif
}

Video::~Video()
{
#ifdef __EMSCRIPTEN__
	SDL_RemoveEventWatch(eventAdded, nullptr);
#endif
	gpu.reset();
#ifndef __EMSCRIPTEN__
	if (vulkanLoaded) {
		SDL_Vulkan_UnloadLibrary();
	}
#endif
	SDL_QuitSubSystem(SDL_INIT_VIDEO);
}

Gpu::Device& Video::device()
{
	if (!gpu) {
#ifdef __EMSCRIPTEN__
		gpu = Gpu::createDevice({});
#else
		if (!vulkanLoaded) {
			if (!SDL_Vulkan_LoadLibrary(nullptr)) {
				throw std::runtime_error(std::string("SDL_Vulkan_LoadLibrary: ") + SDL_GetError());
			}
			vulkanLoaded = true;
		}

		Uint32 count = 0;
		const char* const* extensions = SDL_Vulkan_GetInstanceExtensions(&count);
		if (!extensions) {
			throw std::runtime_error(std::string("SDL_Vulkan_GetInstanceExtensions: ") + SDL_GetError());
		}

		gpu = Gpu::createDevice({
			.driver = reinterpret_cast<Gpu::Driver>(SDL_Vulkan_GetVkGetInstanceProcAddr()),
			.presentationExtensions = std::span(extensions, count),
		});
#endif
	}

	return *gpu;
}

void Video::pump()
{
	if (std::exchange(pumping, true)) {
		return;
	}
	struct Reset
	{
		bool& flag;
		~Reset() { flag = false; }
	} reset{pumping};

	SDL_PumpEvents();

	SDL_Event events[32];
	int count;
	while ((count = SDL_PeepEvents(
				events, static_cast<int>(std::size(events)), SDL_GETEVENT, SDL_EVENT_FIRST, SDL_EVENT_LAST
			)) > 0) {
		for (int i = 0; i < count; i++) {
			if (events[i].type == SDL_EVENT_QUIT) {
				quit = true;
			}
			else if (Window* window = Window::from(SDL_GetWindowFromEvent(&events[i]))) {
				window->dispatch(events[i]);
			}
		}
	}
}

void Video::wait(int timeoutMilliseconds)
{
	SDL_WaitEventTimeout(nullptr, timeoutMilliseconds);
}

void Video::wake()
{
	SDL_Event event{};
	event.type = SDL_EVENT_USER;
	SDL_PushEvent(&event);
}

#ifdef __EMSCRIPTEN__
void Video::defer(int timeoutMilliseconds, bool frame, std::function<void()> function)
{
	deferred.function = std::move(function);
	deferred.presented = frame;
	deferred.timer = emscripten_set_timeout(timerElapsed, timeoutMilliseconds, nullptr);
	if (frame) {
		deferred.frame = emscripten_request_animation_frame(frameArrived, nullptr);
	}
}
#endif

} // namespace RBX::Platform
