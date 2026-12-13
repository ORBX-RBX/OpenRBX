#include "renderlibnew/OgreHardwareVertexBuffer.h"

#include <cstring>

namespace RBX::Render {

OgreHardwareVertexBuffer::OgreHardwareVertexBuffer(
	OgreRenderSystem& renderSystem,
	size_t vertexSize,
	size_t numVertices,
	Ogre::HardwareBuffer::Usage usage,
	bool useShadowBuffer
)
	: HardwareVertexBuffer(vertexSize, numVertices, usage, false, useShadowBuffer),
	  storage(
		  renderSystem, Gpu::BufferUsage::Vertex, mSizeInBytes, (mUsage & HBU_DYNAMIC) && (mUsage & HBU_DISCARDABLE)
	  )
{
}

void* OgreHardwareVertexBuffer::lockImpl(size_t offset, size_t length, LockOptions options)
{
	return storage.lock(offset, length, options);
}

void OgreHardwareVertexBuffer::unlockImpl()
{
}

void OgreHardwareVertexBuffer::readData(size_t offset, size_t length, void* pDest)
{
	void* pSrc = lock(offset, length, HardwareBuffer::HBL_READ_ONLY);
	std::memcpy(pDest, pSrc, length);
	unlock();
}

void OgreHardwareVertexBuffer::writeData(size_t offset, size_t length, const void* pSource, bool discardWholeBuffer)
{
	void* pDst = lock(offset, length, discardWholeBuffer ? HardwareBuffer::HBL_DISCARD : HardwareBuffer::HBL_NORMAL);
	std::memcpy(pDst, pSource, length);
	unlock();
}

} // namespace RBX::Render
