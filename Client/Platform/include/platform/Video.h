#ifndef PLATFORM_VIDEO_H
#define PLATFORM_VIDEO_H

#include "gpu/Device.h"

#include <cstdint>
#include <memory>

#ifdef __EMSCRIPTEN__
#include <functional>
#endif

namespace RBX::Platform {

enum class WindowMode : uint8_t
{
	Embedded,
	TopLevel,
};

class Video
{
public:
	explicit Video(WindowMode mode);
	Video(const Video&) = delete;
	Video& operator=(const Video&) = delete;
	~Video();

	Gpu::Device& device();
	Gpu::Device* loadedDevice() const { return gpu.get(); }
	WindowMode windowMode() const { return mode; }
	bool quitRequested() const { return quit; }
	void pump();
	void wait(int timeoutMilliseconds);
	void wake();
#ifdef __EMSCRIPTEN__
	void defer(int timeoutMilliseconds, bool frame, std::function<void()> function);
#endif

private:
	std::unique_ptr<Gpu::Device> gpu;
	WindowMode mode;
	bool quit = false;
	bool vulkanLoaded = false;
	bool pumping = false;
};

} // namespace RBX::Platform

#endif // PLATFORM_VIDEO_H
