#include "renderlibnew/OgreHardwareIndexBuffer.h"

#include <cstring>

namespace RBX::Render {

OgreHardwareIndexBuffer::OgreHardwareIndexBuffer(
	OgreRenderSystem& renderSystem,
	IndexType idxType,
	size_t numIndexes,
	Ogre::HardwareBuffer::Usage usage,
	bool useShadowBuffer
)
	: HardwareIndexBuffer(idxType, numIndexes, usage, false, useShadowBuffer),
	  storage(renderSystem, Gpu::BufferUsage::Index, mSizeInBytes, (mUsage & HBU_DYNAMIC) && (mUsage & HBU_DISCARDABLE))
{
}

void* OgreHardwareIndexBuffer::lockImpl(size_t offset, size_t length, LockOptions options)
{
	return storage.lock(offset, length, options);
}

void OgreHardwareIndexBuffer::unlockImpl()
{
}

void OgreHardwareIndexBuffer::readData(size_t offset, size_t length, void* pDest)
{
	void* pSrc = lock(offset, length, HardwareBuffer::HBL_READ_ONLY);
	std::memcpy(pDest, pSrc, length);
	unlock();
}

void OgreHardwareIndexBuffer::writeData(size_t offset, size_t length, const void* pSource, bool discardWholeBuffer)
{
	void* pDst = lock(offset, length, discardWholeBuffer ? HardwareBuffer::HBL_DISCARD : HardwareBuffer::HBL_NORMAL);
	std::memcpy(pDst, pSource, length);
	unlock();
}

} // namespace RBX::Render
