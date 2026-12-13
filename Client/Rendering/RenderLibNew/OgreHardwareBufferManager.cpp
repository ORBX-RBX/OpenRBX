#include "renderlibnew/OgreHardwareBufferManager.h"

#include "renderlibnew/OgreHardwareIndexBuffer.h"
#include "renderlibnew/OgreHardwareVertexBuffer.h"

#include <cassert>

namespace RBX::Render {

OgreHardwareBufferManager::OgreHardwareBufferManager(OgreRenderSystem& renderSystem) : renderSystem(renderSystem)
{
}

OgreHardwareBufferManager::~OgreHardwareBufferManager()
{
	destroyAllDeclarations();
	destroyAllBindings();
}

Ogre::HardwareVertexBufferSharedPtr OgreHardwareBufferManager::createVertexBuffer(
	size_t vertexSize, size_t numVerts, Ogre::HardwareBuffer::Usage usage, bool useShadowBuffer
)
{
	assert(numVerts > 0);
	if (useShadowBuffer && !(usage & Ogre::HardwareBuffer::HBU_DISCARDABLE)) {
		useShadowBuffer = false;
		if (usage == Ogre::HardwareBuffer::HBU_DYNAMIC_WRITE_ONLY) {
			usage = Ogre::HardwareBuffer::HBU_DYNAMIC;
		}
		else if (usage == Ogre::HardwareBuffer::HBU_STATIC_WRITE_ONLY) {
			usage = Ogre::HardwareBuffer::HBU_STATIC;
		}
	}
	OgreHardwareVertexBuffer* vbuf =
		new OgreHardwareVertexBuffer(renderSystem, vertexSize, numVerts, usage, useShadowBuffer);
	{
		OGRE_LOCK_MUTEX(mVertexBuffersMutex)
		mVertexBuffers.insert(vbuf);
	}
	return Ogre::HardwareVertexBufferSharedPtr(vbuf);
}

Ogre::HardwareIndexBufferSharedPtr OgreHardwareBufferManager::createIndexBuffer(
	Ogre::HardwareIndexBuffer::IndexType itype,
	size_t numIndexes,
	Ogre::HardwareBuffer::Usage usage,
	bool useShadowBuffer
)
{
	assert(numIndexes > 0);
	if (useShadowBuffer) {
		useShadowBuffer = false;
		if (usage == Ogre::HardwareBuffer::HBU_DYNAMIC_WRITE_ONLY) {
			usage = Ogre::HardwareBuffer::HBU_DYNAMIC;
		}
		else if (usage == Ogre::HardwareBuffer::HBU_STATIC_WRITE_ONLY) {
			usage = Ogre::HardwareBuffer::HBU_STATIC;
		}
	}
	OgreHardwareIndexBuffer* idx = new OgreHardwareIndexBuffer(renderSystem, itype, numIndexes, usage, useShadowBuffer);
	{
		OGRE_LOCK_MUTEX(mIndexBuffersMutex)
		mIndexBuffers.insert(idx);
	}
	return Ogre::HardwareIndexBufferSharedPtr(idx);
}

} // namespace RBX::Render
