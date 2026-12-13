#ifndef RENDERLIBNEW_OGREBUFFERSTORAGE_H
#define RENDERLIBNEW_OGREBUFFERSTORAGE_H

#include "gpu/Device.h"

#include <OgreHardwareBuffer.h>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace RBX::Render {

class OgreRenderSystem;

class OgreBufferStorage
{
public:
	OgreBufferStorage(OgreRenderSystem& renderSystem, Gpu::BufferUsage usage, size_t size, bool dynamic);
	~OgreBufferStorage();

	OgreBufferStorage(const OgreBufferStorage&) = delete;
	OgreBufferStorage& operator=(const OgreBufferStorage&) = delete;

	const std::byte* getData() const { return bytes.data(); }
	void* lock(size_t offset, size_t length, Ogre::HardwareBuffer::LockOptions options);
	Gpu::Buffer bind(uint32_t& offset);

private:
	OgreRenderSystem& renderSystem;
	Gpu::BufferUsage usage;
	bool dynamic;
	std::vector<std::byte> bytes;
	bool modified = true;
	bool discarded = false;
	bool overwritten = false;
	size_t modifiedBegin = SIZE_MAX;
	size_t modifiedEnd = 0;
	Gpu::Buffer buffer;
	uint32_t bufferOffset = 0;
	std::byte* bufferData = nullptr;
	size_t bufferSize = 0;
	uint64_t bufferFrame = 0;
};

} // namespace RBX::Render

#endif // RENDERLIBNEW_OGREBUFFERSTORAGE_H
