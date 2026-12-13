#ifndef RENDERLIBNEW_OGREGPUPROGRAMMANAGER_H
#define RENDERLIBNEW_OGREGPUPROGRAMMANAGER_H

#include <OgreGpuProgramManager.h>

namespace RBX::Render {

class OgreRenderSystem;

class OgreGpuProgramManager : public Ogre::GpuProgramManager
{
public:
	explicit OgreGpuProgramManager(OgreRenderSystem& renderSystem);
	~OgreGpuProgramManager() override;

protected:
	Ogre::Resource* createImpl(
		const Ogre::String& name,
		Ogre::ResourceHandle handle,
		const Ogre::String& group,
		bool isManual,
		Ogre::ManualResourceLoader* loader,
		const Ogre::NameValuePairList* createParams
	) override;
	Ogre::Resource* createImpl(
		const Ogre::String& name,
		Ogre::ResourceHandle handle,
		const Ogre::String& group,
		bool isManual,
		Ogre::ManualResourceLoader* loader,
		Ogre::GpuProgramType gptype,
		const Ogre::String& syntaxCode
	) override;

private:
	OgreRenderSystem& renderSystem;
};

} // namespace RBX::Render

#endif // RENDERLIBNEW_OGREGPUPROGRAMMANAGER_H
