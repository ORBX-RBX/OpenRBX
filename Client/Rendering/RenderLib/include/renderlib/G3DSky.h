#ifndef RENDERLIB_G3DSKY_H
#define RENDERLIB_G3DSKY_H

#include "gpu/Device.h"
#include "renderlib/G3DRenderDevice.h"
#include "renderlib/G3DTexture.h"

#include <G3D/Array.h>
#include <G3D/Color4.h>
#include <G3D/Vector4.h>
#include <GLG3D/LightingParameters.h>
#include <memory>
#include <string>

namespace RBX::Render {

class G3DSky
{
public:
	static std::shared_ptr<G3DSky> fromFile(
		Gpu::Device& device,
		const std::string& directory,
		const std::string& filename = "plainsky/null_plainsky512_*.jpg",
		bool drawCelestialBodies = true
	);
	static std::shared_ptr<G3DSky> fromFile(
		Gpu::Device& device, const std::string& directory, const std::string* filename, bool drawCelestialBodies = true
	);

	G3DSky(const G3DSky&) = delete;
	G3DSky& operator=(const G3DSky&) = delete;
	~G3DSky();

	void setNumStars(int numStars);

	void render(G3DRenderDevice* renderDevice, const G3D::LightingParameters& lighting);
	void renderLensFlare(G3DRenderDevice* renderDevice, const G3D::LightingParameters& lighting);

	const std::shared_ptr<G3DTexture>& getEnvironmentMap() const { return cubeMap; }

private:
	enum class Occlusion : uint32_t
	{
		None,
		Fraction,
		Attenuation,
	};

	G3DSky(
		Gpu::Device& device,
		const std::shared_ptr<G3DTexture>& cubeMap,
		const std::string& directory,
		bool drawCelestialBodies
	);

	static void hackProjectionMatrix(G3DRenderDevice* renderDevice);
	static void drawCelestialSphere(
		G3DRenderDevice* renderDevice,
		const G3D::Vector4& C,
		const G3D::Vector4& X,
		const G3D::Vector4& Y,
		const double r,
		const G3D::Color4 color,
		const Gpu::Draw& draw = {},
		bool sampleDepth = false
	);

	void sendStars();
	void vertex(G3DRenderDevice* renderDevice, float x, float y, float z) const;
	void renderBox(G3DRenderDevice* renderDevice) const;
	void drawSun(G3DRenderDevice* renderDevice, const G3D::LightingParameters& lighting);
	void drawMoonAndStars(G3DRenderDevice* renderDevice, const G3D::LightingParameters& lighting);
	Gpu::Pipeline pipeline(G3DRenderDevice* renderDevice, Gpu::Shader vertexShader, Gpu::Shader fragmentShader) const;
	Gpu::UniformBinding skyBlock(
		G3DRenderDevice* renderDevice,
		const G3D::Color3& color,
		float pointScale,
		float brightness,
		Occlusion occlusion,
		const int* sunColumn,
		const int* sunRow
	) const;

	Gpu::Device& device;
	Gpu::Shader boxVertex;
	Gpu::Shader boxFragment;
	Gpu::Shader starVertex;
	Gpu::Shader starFragment;
	Gpu::Shader flareVertex;
	Gpu::Shader flareMultisampleVertex;
	Gpu::Buffer starBuffer;
	std::shared_ptr<G3DTexture> cubeMap;
	std::shared_ptr<G3DTexture> sun;
	std::shared_ptr<G3DTexture> moon;
	std::shared_ptr<G3DTexture> disk;
	std::shared_ptr<G3DTexture> sunRays;
	G3D::Array<G3D::Vector4> star;
	G3D::Array<float> starIntensity;
	bool drawCelestialBodies;
};

} // namespace RBX::Render

#endif // RENDERLIB_G3DSKY_H
