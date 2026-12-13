#ifndef RENDERLIBNEW_OGREGPUPROGRAM_H
#define RENDERLIBNEW_OGREGPUPROGRAM_H

#include "gpu/Device.h"

#include <OgreGpuProgram.h>

namespace RBX::Render {

class OgreRenderSystem;

class OgreGpuProgram : public Ogre::GpuProgram
{
public:
	OgreGpuProgram(
		OgreRenderSystem& renderSystem,
		Ogre::ResourceManager* creator,
		const Ogre::String& name,
		Ogre::ResourceHandle handle,
		const Ogre::String& group,
		bool isManual,
		Ogre::ManualResourceLoader* loader
	);
	~OgreGpuProgram() override;

	Gpu::Shader getVertexShader() const { return vertexShader; }

protected:
	void loadFromSource() override;
	void unloadImpl() override;

private:
	OgreRenderSystem& renderSystem;
	Gpu::Shader vertexShader;
};

} // namespace RBX::Render

#endif // RENDERLIBNEW_OGREGPUPROGRAM_H
