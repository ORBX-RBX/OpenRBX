#include "renderlibnew/OgrePlugin.h"

#include "renderlibnew/OgreRenderSystem.h"

#include <OgreRoot.h>

namespace RBX::Render {

OgrePlugin::OgrePlugin(Gpu::Device& device) : device(device)
{
}

const Ogre::String& OgrePlugin::getName() const
{
	static const Ogre::String name = "Gpu RenderSystem";
	return name;
}

void OgrePlugin::install()
{
	renderSystem = new OgreRenderSystem(device);
	Ogre::Root::getSingleton().addRenderSystem(renderSystem);
}

void OgrePlugin::initialise()
{
}

void OgrePlugin::shutdown()
{
}

void OgrePlugin::uninstall()
{
	delete renderSystem;
	renderSystem = nullptr;
}

} // namespace RBX::Render
