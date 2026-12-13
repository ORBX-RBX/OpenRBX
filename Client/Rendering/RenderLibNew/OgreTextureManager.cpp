#include "renderlibnew/OgreTextureManager.h"

#include "renderlibnew/OgreTexture.h"

#include <OgreResourceGroupManager.h>

namespace RBX::Render {

OgreTextureManager::OgreTextureManager(OgreRenderSystem& renderSystem) : renderSystem(renderSystem)
{
	Ogre::ResourceGroupManager::getSingleton()._registerResourceManager(mResourceType, this);
}

OgreTextureManager::~OgreTextureManager()
{
	Ogre::ResourceGroupManager::getSingleton()._unregisterResourceManager(mResourceType);
}

Ogre::Resource* OgreTextureManager::createImpl(
	const Ogre::String& name,
	Ogre::ResourceHandle handle,
	const Ogre::String& group,
	bool isManual,
	Ogre::ManualResourceLoader* loader,
	const Ogre::NameValuePairList* createParams
)
{
	return new OgreTexture(renderSystem, this, name, handle, group, isManual, loader);
}

Ogre::PixelFormat OgreTextureManager::getNativeFormat(Ogre::TextureType ttype, Ogre::PixelFormat format, int usage)
{
	return format == Ogre::PF_UNKNOWN ? Ogre::PF_A8R8G8B8 : OgreTexture::nativeFormat(format);
}

bool OgreTextureManager::isHardwareFilteringSupported(
	Ogre::TextureType ttype, Ogre::PixelFormat format, int usage, bool preciseFormatOnly
)
{
	return !preciseFormatOnly || OgreTexture::nativeFormat(format) == format;
}

} // namespace RBX::Render
