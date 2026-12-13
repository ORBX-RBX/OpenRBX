#ifndef PLATFORM_VIDEO_H
#define PLATFORM_VIDEO_H

#include "gpu/Device.h"

#include <memory>

namespace RBX::Platform {

class Video
{
public:
	Video();
	Video(const Video&) = delete;
	Video& operator=(const Video&) = delete;
	~Video();

	Gpu::Device& device();
	Gpu::Device* loadedDevice() const { return gpu.get(); }
	void pump();

private:
	std::unique_ptr<Gpu::Device> gpu;
	bool vulkanLoaded = false;
	bool pumping = false;
};

} // namespace RBX::Platform

#endif // PLATFORM_VIDEO_H
