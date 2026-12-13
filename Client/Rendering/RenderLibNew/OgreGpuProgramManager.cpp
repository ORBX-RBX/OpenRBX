#include "renderlibnew/OgreGpuProgramManager.h"

#include "renderlibnew/OgreGpuProgram.h"

#include <OgreException.h>
#include <OgreResourceGroupManager.h>

namespace RBX::Render {

OgreGpuProgramManager::OgreGpuProgramManager(OgreRenderSystem& renderSystem) : renderSystem(renderSystem)
{
	Ogre::ResourceGroupManager::getSingleton()._registerResourceManager(mResourceType, this);
}

OgreGpuProgramManager::~OgreGpuProgramManager()
{
	Ogre::ResourceGroupManager::getSingleton()._unregisterResourceManager(mResourceType);
}

Ogre::Resource* OgreGpuProgramManager::createImpl(
	const Ogre::String& name,
	Ogre::ResourceHandle handle,
	const Ogre::String& group,
	bool isManual,
	Ogre::ManualResourceLoader* loader,
	const Ogre::NameValuePairList* createParams
)
{
	Ogre::NameValuePairList::const_iterator paramIt;
	if (!createParams || (paramIt = createParams->find("type")) == createParams->end()) {
		OGRE_EXCEPT(
			Ogre::Exception::ERR_INVALIDPARAMS,
			"You must supply a 'type' parameter",
			"OgreGpuProgramManager::createImpl"
		);
	}

	if (paramIt->second == "vertex_program") {
		return new OgreGpuProgram(renderSystem, this, name, handle, group, isManual, loader);
	}

	OGRE_EXCEPT(
		Ogre::Exception::ERR_NOT_IMPLEMENTED, "Fragment programs are not supported", "OgreGpuProgramManager::createImpl"
	);
}

Ogre::Resource* OgreGpuProgramManager::createImpl(
	const Ogre::String& name,
	Ogre::ResourceHandle handle,
	const Ogre::String& group,
	bool isManual,
	Ogre::ManualResourceLoader* loader,
	Ogre::GpuProgramType gptype,
	const Ogre::String& syntaxCode
)
{
	if (gptype == Ogre::GPT_VERTEX_PROGRAM) {
		return new OgreGpuProgram(renderSystem, this, name, handle, group, isManual, loader);
	}

	OGRE_EXCEPT(
		Ogre::Exception::ERR_NOT_IMPLEMENTED, "Fragment programs are not supported", "OgreGpuProgramManager::createImpl"
	);
}

} // namespace RBX::Render
