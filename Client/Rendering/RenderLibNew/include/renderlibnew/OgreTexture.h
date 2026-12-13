#ifndef RENDERLIBNEW_OGRETEXTURE_H
#define RENDERLIBNEW_OGRETEXTURE_H

#include "gpu/Device.h"

#include <OgreHardwarePixelBuffer.h>
#include <OgreTexture.h>
#include <vector>

namespace RBX::Render {

class OgreRenderSystem;

class OgreTexture : public Ogre::Texture
{
public:
	OgreTexture(
		OgreRenderSystem& renderSystem,
		Ogre::ResourceManager* creator,
		const Ogre::String& name,
		Ogre::ResourceHandle handle,
		const Ogre::String& group,
		bool isManual,
		Ogre::ManualResourceLoader* loader
	);
	~OgreTexture() override;

	static Ogre::PixelFormat nativeFormat(Ogre::PixelFormat format);

	Ogre::HardwarePixelBufferSharedPtr getBuffer(size_t face = 0, size_t mipmap = 0) override;

	Gpu::Texture getGpuTexture();
	void _notifyModified() { modified = true; }

protected:
	void loadImpl() override;
	void createInternalResourcesImpl() override;
	void freeInternalResourcesImpl() override;

private:
	OgreRenderSystem& renderSystem;
	std::vector<Ogre::HardwarePixelBufferSharedPtr> surfaces;
	size_t levels = 1;
	bool modified = true;
	Gpu::Texture texture;
};

} // namespace RBX::Render

#endif // RENDERLIBNEW_OGRETEXTURE_H
