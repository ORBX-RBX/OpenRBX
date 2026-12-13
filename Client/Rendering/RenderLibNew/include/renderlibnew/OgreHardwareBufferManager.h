#ifndef RENDERLIBNEW_OGREHARDWAREBUFFERMANAGER_H
#define RENDERLIBNEW_OGREHARDWAREBUFFERMANAGER_H

#include <OgreHardwareBufferManager.h>

namespace RBX::Render {

class OgreRenderSystem;

class OgreHardwareBufferManager : public Ogre::HardwareBufferManager
{
public:
	explicit OgreHardwareBufferManager(OgreRenderSystem& renderSystem);
	~OgreHardwareBufferManager() override;

	Ogre::HardwareVertexBufferSharedPtr createVertexBuffer(
		size_t vertexSize, size_t numVerts, Ogre::HardwareBuffer::Usage usage, bool useShadowBuffer = false
	) override;
	Ogre::HardwareIndexBufferSharedPtr createIndexBuffer(
		Ogre::HardwareIndexBuffer::IndexType itype,
		size_t numIndexes,
		Ogre::HardwareBuffer::Usage usage,
		bool useShadowBuffer = false
	) override;

private:
	OgreRenderSystem& renderSystem;
};

} // namespace RBX::Render

#endif // RENDERLIBNEW_OGREHARDWAREBUFFERMANAGER_H
