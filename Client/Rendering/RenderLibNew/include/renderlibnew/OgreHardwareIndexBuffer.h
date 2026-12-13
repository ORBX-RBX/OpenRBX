#ifndef RENDERLIBNEW_OGREHARDWAREINDEXBUFFER_H
#define RENDERLIBNEW_OGREHARDWAREINDEXBUFFER_H

#include "renderlibnew/OgreBufferStorage.h"

#include <OgreHardwareIndexBuffer.h>

namespace RBX::Render {

class OgreHardwareIndexBuffer : public Ogre::HardwareIndexBuffer
{
public:
	OgreHardwareIndexBuffer(
		OgreRenderSystem& renderSystem,
		IndexType idxType,
		size_t numIndexes,
		Ogre::HardwareBuffer::Usage usage,
		bool useShadowBuffer
	);

	void readData(size_t offset, size_t length, void* pDest) override;
	void writeData(size_t offset, size_t length, const void* pSource, bool discardWholeBuffer = false) override;

	const std::byte* getData() const { return storage.getData(); }
	Gpu::Buffer bind(uint32_t& offset) { return storage.bind(offset); }

protected:
	void* lockImpl(size_t offset, size_t length, LockOptions options) override;
	void unlockImpl() override;

private:
	OgreBufferStorage storage;
};

} // namespace RBX::Render

#endif // RENDERLIBNEW_OGREHARDWAREINDEXBUFFER_H
