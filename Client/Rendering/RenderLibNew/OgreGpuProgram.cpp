#include "renderlibnew/OgreGpuProgram.h"

#include "renderlibnew/OgreRenderSystem.h"

#include <OgreException.h>
#include <OgreLogManager.h>
#include <OgreShadowVolumeExtrudeProgram.h>
#include <shaders/vertexShadowExtrudeDirLight.h>
#include <shaders/vertexShadowExtrudeDirLightFinite.h>
#include <shaders/vertexShadowExtrudePointLight.h>
#include <shaders/vertexShadowExtrudePointLightFinite.h>
#include <span>

namespace RBX::Render {

namespace {

struct Program
{
	Ogre::Light::LightTypes type;
	bool finite;
	std::span<const uint32_t> code;
};

} // namespace

OgreGpuProgram::OgreGpuProgram(
	OgreRenderSystem& renderSystem,
	Ogre::ResourceManager* creator,
	const Ogre::String& name,
	Ogre::ResourceHandle handle,
	const Ogre::String& group,
	bool isManual,
	Ogre::ManualResourceLoader* loader
)
	: Ogre::GpuProgram(creator, name, handle, group, isManual, loader), renderSystem(renderSystem)
{
	mType = Ogre::GPT_VERTEX_PROGRAM;
	if (createParamDictionary("OgreGpuProgram")) {
		setupBaseParamDictionary();
	}
}

OgreGpuProgram::~OgreGpuProgram()
{
	unload();
}

void OgreGpuProgram::loadFromSource()
{
	const Program programs[] = {
		{Ogre::Light::LT_POINT,
		 false,
		 {::vertexShadowExtrudePointLight, ::vertexShadowExtrudePointLight_sizeInBytes / sizeof(uint32_t)}},
		{Ogre::Light::LT_DIRECTIONAL,
		 false,
		 {::vertexShadowExtrudeDirLight, ::vertexShadowExtrudeDirLight_sizeInBytes / sizeof(uint32_t)}},
		{Ogre::Light::LT_POINT,
		 true,
		 {::vertexShadowExtrudePointLightFinite, ::vertexShadowExtrudePointLightFinite_sizeInBytes / sizeof(uint32_t)}},
		{Ogre::Light::LT_DIRECTIONAL,
		 true,
		 {::vertexShadowExtrudeDirLightFinite, ::vertexShadowExtrudeDirLightFinite_sizeInBytes / sizeof(uint32_t)}},
	};

	for (const Program& program : programs) {
		for (bool debug : {false, true}) {
			if (mSource !=
				Ogre::ShadowVolumeExtrudeProgram::getProgramSource(program.type, mSyntaxCode, program.finite, debug)) {
				continue;
			}

			if (isSupported()) {
				vertexShader = renderSystem.getDevice().shader(program.code);
			}
			else {
				Ogre::LogManager::getSingleton().logMessage(
					"Unsupported vertex shader '" + mName + "' was not loaded."
				);
			}
			return;
		}
	}

	OGRE_EXCEPT(
		Ogre::Exception::ERR_RENDERINGAPI_ERROR, "Cannot assemble shader " + mName, "OgreGpuProgram::loadFromSource"
	);
}

void OgreGpuProgram::unloadImpl()
{
	vertexShader = {};
}

} // namespace RBX::Render
