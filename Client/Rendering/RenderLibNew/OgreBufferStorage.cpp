#include "renderlibnew/OgreBufferStorage.h"

#include "renderlibnew/OgreRenderSystem.h"

#include <algorithm>

namespace RBX::Render {

OgreBufferStorage::OgreBufferStorage(OgreRenderSystem& renderSystem, Gpu::BufferUsage usage, size_t size, bool dynamic)
	: renderSystem(renderSystem), usage(usage), dynamic(dynamic), bytes(size)
{
}

OgreBufferStorage::~OgreBufferStorage()
{
	if (buffer && !dynamic) {
		renderSystem._destroy(buffer);
	}
}

void* OgreBufferStorage::lock(size_t offset, size_t length, Ogre::HardwareBuffer::LockOptions options)
{
	switch (options) {
	case Ogre::HardwareBuffer::HBL_READ_ONLY:
		return bytes.data() + offset;
	case Ogre::HardwareBuffer::HBL_DISCARD:
		discarded = true;
		overwritten = false;
		modifiedBegin = offset;
		modifiedEnd = offset + length;
		break;
	case Ogre::HardwareBuffer::HBL_NO_OVERWRITE:
		modifiedBegin = std::min(modifiedBegin, offset);
		modifiedEnd = std::max(modifiedEnd, offset + length);
		break;
	default:
		overwritten = true;
		modifiedBegin = std::min(modifiedBegin, offset);
		modifiedEnd = std::max(modifiedEnd, offset + length);
		break;
	}
	modified = true;
	return bytes.data() + offset;
}

Gpu::Buffer OgreBufferStorage::bind(uint32_t& offset)
{
	if (dynamic) {
		const uint64_t frame = renderSystem._getFrameSerial();
		if (bufferFrame != frame || discarded || overwritten || (modified && modifiedEnd > bufferSize)) {
			const size_t begin = discarded ? modifiedBegin : 0;
			const size_t end = discarded ? modifiedEnd : bytes.size();
			Gpu::Transient transient = renderSystem.getDevice().allocate(usage, static_cast<uint32_t>(end));
			std::copy(bytes.data() + begin, bytes.data() + end, transient.data + begin);

			buffer = transient.buffer;
			bufferOffset = transient.offset;
			bufferData = transient.data;
			bufferSize = end;
			bufferFrame = frame;
		}
		else if (modified) {
			std::copy(bytes.data() + modifiedBegin, bytes.data() + modifiedEnd, bufferData + modifiedBegin);
		}
		discarded = false;
		overwritten = false;
		modifiedBegin = SIZE_MAX;
		modifiedEnd = 0;
		modified = false;
	}
	else if (modified) {
		if (buffer) {
			renderSystem._destroy(buffer);
		}

		buffer = renderSystem.getDevice().createBuffer(usage, bytes);
		bufferOffset = 0;
		modified = false;
	}

	offset = bufferOffset;
	return buffer;
}

} // namespace RBX::Render
