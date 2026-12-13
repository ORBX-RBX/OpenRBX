#include "renderlibnew/EffectSettings.h"

#include "renderlib/G3DRenderDevice.h"

#include <algorithm>

namespace RBX::RenderNew {

inline static bool brighter(const G3D::GLight& A, const G3D::GLight& B)
{
	return A.color.average() * (1.2 - A.position.w) > B.color.average() * (1.2 - B.position.w);
}

G3D::ReferenceCountedPointer<G3D::Lighting> EffectSettings::update(
	float shadingDetail,
	float meshDetail,
	bool shadows,
	float cameraDistanceFromCharacters,
	const G3D::ReferenceCountedPointer<G3D::Lighting>& desiredLighting,
	const G3D::LightingParameters& desiredSkyParameters,
	G3D::LightingParameters& outSkyParameters
)
{
	int numLights = desiredLighting->lightArray.size();
	int numShadowLights = G3D::iMin(desiredLighting->shadowedLightArray.size(), 8);
	int maxLights = Render::G3DRenderDevice::MAX_LIGHTS - 3;
	int numNonShadowLights = numLights >= maxLights ? maxLights : numLights;
	numNonShadowLights = numNonShadowLights > 0 ? numNonShadowLights : 0;

	_groundLOD = 1.0f;
	_LODShift = 0.0f;
	_skyBox = false;
	_alphaBlendShadowLights = true;
	_stencilShadows = false;
	_useAllLightsInUnshadowedPass = false;
	_hemisphereLighting = false;
	_farCullZ = -G3D::inf();

	G3D::ReferenceCountedPointer<G3D::Lighting> lighting = G3D::Lighting::create();
	*lighting = *desiredLighting;

	static const float SKY_BOX = 10.0f;
	if (shadingDetail >= SKY_BOX) {
		_skyBox = true;
	}

	_groundLOD = G3D::lerp(0.0f, 1.0f, (float) (meshDetail / 100.0));

	if (shadingDetail >= 30.0) {
		_hemisphereLighting = true;
	}

	_LODShift = G3D::lerp(-1.0f, 1.0f, (float) (meshDetail / 100.0));

	if (shadows && numShadowLights > 0) {
		_stencilShadows = true;
		numShadowLights = 1;

		if (numNonShadowLights == 0) {
			_alphaBlendShadowLights = false;
		}
	}

	lighting->shadowedLightArray.sort(brighter);

	int excessShadowLights = lighting->shadowedLightArray.size() - numShadowLights;

	if (excessShadowLights > 0) {
		for (int i = 0; i < excessShadowLights; i++) {
			lighting->lightArray.append(
				lighting->shadowedLightArray[lighting->shadowedLightArray.size() - excessShadowLights + i]
			);
		}

		lighting->shadowedLightArray.resize(lighting->shadowedLightArray.size() - excessShadowLights, true);
	}

	lighting->lightArray.sort(brighter);

	int excessLights = lighting->lightArray.size() - numNonShadowLights;

	if (excessLights > 0) {
		lighting->lightArray.resize(lighting->lightArray.size() - excessLights, true);
	}

	_useAllLightsInUnshadowedPass = _stencilShadows == false;

	static const float brighten = 1.0f;
	for (int i = 0; i < lighting->lightArray.size(); i++) {
		lighting->lightArray[i].color *= brighten;
	}

	for (int i = 0; i < lighting->shadowedLightArray.size(); i++) {
		lighting->shadowedLightArray[i].color *= brighten;
	}

	outSkyParameters = desiredSkyParameters;

	return lighting;
}

} // namespace RBX::RenderNew
