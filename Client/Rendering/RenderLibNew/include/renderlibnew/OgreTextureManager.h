#ifndef RENDERLIBNEW_OGRETEXTUREMANAGER_H
#define RENDERLIBNEW_OGRETEXTUREMANAGER_H

#include <OgreTextureManager.h>

namespace RBX::Render {

class OgreRenderSystem;

class OgreTextureManager : public Ogre::TextureManager
{
public:
	explicit OgreTextureManager(OgreRenderSystem& renderSystem);
	~OgreTextureManager() override;

	Ogre::PixelFormat getNativeFormat(Ogre::TextureType ttype, Ogre::PixelFormat format, int usage) override;
	bool isHardwareFilteringSupported(
		Ogre::TextureType ttype, Ogre::PixelFormat format, int usage, bool preciseFormatOnly = false
	) override;

protected:
	Ogre::Resource* createImpl(
		const Ogre::String& name,
		Ogre::ResourceHandle handle,
		const Ogre::String& group,
		bool isManual,
		Ogre::ManualResourceLoader* loader,
		const Ogre::NameValuePairList* createParams
	) override;

private:
	OgreRenderSystem& renderSystem;
};

} // namespace RBX::Render

#endif // RENDERLIBNEW_OGRETEXTUREMANAGER_H
