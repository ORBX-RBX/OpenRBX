#ifndef RENDERLIBNEW_OGREPLUGIN_H
#define RENDERLIBNEW_OGREPLUGIN_H

#include "gpu/Device.h"

#include <OgrePlugin.h>

namespace RBX::Render {

class OgreRenderSystem;

class OgrePlugin : public Ogre::Plugin
{
public:
	explicit OgrePlugin(Gpu::Device& device);

	const Ogre::String& getName() const override;
	void install() override;
	void initialise() override;
	void shutdown() override;
	void uninstall() override;

private:
	Gpu::Device& device;
	OgreRenderSystem* renderSystem = nullptr;
};

} // namespace RBX::Render

#endif // RENDERLIBNEW_OGREPLUGIN_H
