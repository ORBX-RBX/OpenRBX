#ifndef RENDERLIBNEW_OGREHARDWAREVERTEXBUFFER_H
#define RENDERLIBNEW_OGREHARDWAREVERTEXBUFFER_H

#include "renderlibnew/OgreBufferStorage.h"

#include <OgreHardwareVertexBuffer.h>

namespace RBX::Render {

class OgreHardwareVertexBuffer : public Ogre::HardwareVertexBuffer
{
public:
	OgreHardwareVertexBuffer(
		OgreRenderSystem& renderSystem,
		size_t vertexSize,
		size_t numVertices,
		Ogre::HardwareBuffer::Usage usage,
		bool useShadowBuffer
	);

	void readData(size_t offset, size_t length, void* pDest) override;
	void writeData(size_t offset, size_t length, const void* pSource, bool discardWholeBuffer = false) override;

	Gpu::Buffer bind(uint32_t& offset) { return storage.bind(offset); }

protected:
	void* lockImpl(size_t offset, size_t length, LockOptions options) override;
	void unlockImpl() override;

private:
	OgreBufferStorage storage;
};

} // namespace RBX::Render

#endif // RENDERLIBNEW_OGREHARDWAREVERTEXBUFFER_H
