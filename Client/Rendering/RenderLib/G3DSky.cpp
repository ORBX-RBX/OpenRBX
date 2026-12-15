#include "renderlib/G3DSky.h"

#include <G3D/BinaryInput.h>
#include <G3D/Color3.h>
#include <G3D/CoordinateFrame.h>
#include <G3D/Matrix4.h>
#include <G3D/Vector2.h>
#include <G3D/Vector3.h>
#include <G3D/fileutils.h>
#include <G3D/g3dmath.h>
#include <cmath>
#include <cstring>
#include <shaders/fragmentSkyBox.h>
#include <shaders/fragmentStar.h>
#include <shaders/vertexFlare.h>
#include <shaders/vertexFlareMultisample.h>
#include <shaders/vertexSkyBox.h>
#include <shaders/vertexStar.h>
#include <span>
#include <vector>

namespace RBX::Render {

namespace {

constexpr uint32_t starCornerCount = 6;
constexpr int sunSampleCount = 3;

struct SkyBlock
{
	float color[4];
	float pointScale;
	float brightness;
	uint32_t occlusion;
	uint32_t padding;
	int32_t sunColumn[4];
	int32_t sunRow[4];
};

static_assert(sizeof(SkyBlock) <= Gpu::sharedBlockSize);

struct StarVertex
{
	float position[3];
	float intensity;
};

float shortToFloat(G3D::int16 x)
{
	return (2.0f * x + 1.0f) * (1.0f / 65535.0f);
}

} // namespace

std::shared_ptr<G3DSky> G3DSky::fromFile(
	Gpu::Device& device, const std::string& directory, const std::string& filename, bool drawCelestialBodies
)
{
	std::string f[6];
	f[0] = filename;

	return fromFile(device, directory, f, drawCelestialBodies);
}

std::shared_ptr<G3DSky> G3DSky::fromFile(
	Gpu::Device& device, const std::string& directory, const std::string* filename, bool drawCelestialBodies
)
{
	std::string filenameBase;
	std::string filenameExt;

	if (filename[1] == "") {
		G3DTexture::splitFilenameAtWildCard(filename[0], filenameBase, filenameExt);

		if (!G3D::fileExists(filenameBase + "up" + filenameExt)) {
			filenameBase = directory + filenameBase;
		}
	}

	const G3DTexture::Settings settings = {
		.interpolateMode = G3DTexture::TRILINEAR_MIPMAP,
		.wrapMode = Gpu::Address::Clamp,
		.maxAnisotropy = 1.0f,
	};
	std::shared_ptr<G3DTexture> cubeMap;

	if (filename[1] == "") {
		cubeMap = G3DTexture::fromFile(
			device, filenameBase + "*" + filenameExt, Gpu::Format::Rgb8, G3DTexture::DIM_CUBE_MAP, settings
		);
	}
	else {
		cubeMap = G3DTexture::fromFile(device, filename, Gpu::Format::Rgb8, G3DTexture::DIM_CUBE_MAP, settings);
	}

	return std::shared_ptr<G3DSky>(new G3DSky(device, cubeMap, directory, drawCelestialBodies));
}

G3DSky::G3DSky(
	Gpu::Device& device,
	const std::shared_ptr<G3DTexture>& cubeMap,
	const std::string& directory,
	bool drawCelestialBodies
)
	: device(device), cubeMap(cubeMap), drawCelestialBodies(drawCelestialBodies)
{
	if (drawCelestialBodies) {
		const G3DTexture::Settings settings = {
			.interpolateMode = G3DTexture::BILINEAR_NO_MIPMAP,
			.wrapMode = Gpu::Address::Border,
			.maxAnisotropy = 1.0f,
		};

		moon = G3DTexture::fromTwoFiles(
			device, directory + "moon.jpg", directory + "moon-alpha.jpg", Gpu::Format::Rgba8, settings
		);
		sun = G3DTexture::fromFile(device, directory + "sun.jpg", Gpu::Format::Rgb8, G3DTexture::DIM_2D, settings);
		disk =
			G3DTexture::fromFile(device, directory + "lensflare.jpg", Gpu::Format::Rgb8, G3DTexture::DIM_2D, settings);
		sunRays =
			G3DTexture::fromFile(device, directory + "sun-rays.jpg", Gpu::Format::Rgb8, G3DTexture::DIM_2D, settings);

		int i = 0;

		if (G3D::fileExists(directory + "real.str")) {
			G3D::BinaryInput in(directory + "real.str", G3D::G3D_LITTLE_ENDIAN, true);
			G3D::int16 numStars;
			G3D::float32 x, y, z;

			in.readString(5);

			numStars = in.readInt16();
			star.resize(numStars);
			starIntensity.resize(numStars);

			for (i = 0; i < numStars; i++) {
				x = shortToFloat(in.readInt16());
				y = shortToFloat(in.readInt16());
				z = shortToFloat(in.readInt16());

				star[i] = G3D::Vector4(x, y, z, 0);

				starIntensity[i] = G3D::square(shortToFloat(in.readInt16())) + .3f;
			}
		}
		else {
			star.resize(3000);
			starIntensity.resize(star.size());
			for (i = star.size() - 1; i >= 0; --i) {
				star[i] = G3D::Vector4(G3D::Vector3::random(), 0);
				starIntensity[i] = G3D::square(G3D::uniformRandom()) + .3f;
			}
		}
	}

	sendStars();

	boxVertex = device.shader({::vertexSkyBox, ::vertexSkyBox_sizeInBytes / sizeof(uint32_t)});
	boxFragment = device.shader({::fragmentSkyBox, ::fragmentSkyBox_sizeInBytes / sizeof(uint32_t)});
	starVertex = device.shader({::vertexStar, ::vertexStar_sizeInBytes / sizeof(uint32_t)});
	starFragment = device.shader({::fragmentStar, ::fragmentStar_sizeInBytes / sizeof(uint32_t)});
	flareVertex = device.shader({::vertexFlare, ::vertexFlare_sizeInBytes / sizeof(uint32_t)});
	flareMultisampleVertex =
		device.shader({::vertexFlareMultisample, ::vertexFlareMultisample_sizeInBytes / sizeof(uint32_t)});
}

G3DSky::~G3DSky()
{
	if (starBuffer) {
		device.destroy(starBuffer);
	}
}

void G3DSky::sendStars()
{
	if (starBuffer) {
		device.destroy(starBuffer);
		starBuffer = {};
	}

	if (star.size() <= 0) {
		return;
	}

	std::vector<StarVertex> vertices;
	vertices.reserve(star.size());

	for (int i = star.size() - 1; i >= 0; --i) {
		vertices.push_back({{star[i].x, star[i].y, star[i].z}, starIntensity[i]});
	}

	starBuffer = device.createBuffer(Gpu::BufferUsage::Vertex, std::as_bytes(std::span(vertices)));
}

Gpu::Pipeline G3DSky::pipeline(
	G3DRenderDevice* renderDevice, Gpu::Shader vertexShader, Gpu::Shader fragmentShader
) const
{
	Gpu::PipelineDesc pipelineDesc = renderDevice->currentPipelineDesc();
	pipelineDesc.vertex = vertexShader;
	pipelineDesc.fragment = fragmentShader;
	pipelineDesc.layout = G3DRenderDevice::immediateLayout();

	return renderDevice->pipeline(pipelineDesc);
}

Gpu::UniformBinding G3DSky::skyBlock(
	G3DRenderDevice* renderDevice,
	const G3D::Color3& color,
	float pointScale,
	float brightness,
	Occlusion occlusion,
	const int* sunColumn,
	const int* sunRow
) const
{
	SkyBlock block = {};

	block.color[0] = color.r;
	block.color[1] = color.g;
	block.color[2] = color.b;
	block.color[3] = 1.0f;
	block.pointScale = pointScale;
	block.brightness = brightness;
	block.occlusion = (uint32_t) occlusion;

	if (sunColumn) {
		for (int i = 0; i < sunSampleCount; i++) {
			block.sunColumn[i] = sunColumn[i];
			block.sunRow[i] = sunRow[i];
		}
	}

	Gpu::Transient transient = renderDevice->getDevice().allocate(Gpu::BufferUsage::Uniform, sizeof(block));
	std::memcpy(transient.data, &block, sizeof(block));

	return {transient.buffer, transient.offset};
}

void G3DSky::drawCelestialSphere(
	G3DRenderDevice* renderDevice,
	const G3D::Vector4& C,
	const G3D::Vector4& X,
	const G3D::Vector4& Y,
	const double r,
	const G3D::Color4 color,
	const Gpu::Draw& draw,
	bool sampleDepth
)
{
	renderDevice->setColor(color);
	renderDevice->beginPrimitive(G3DRenderDevice::QUADS);
	renderDevice->setTexCoord(0, G3D::Vector2(0, 0));
	renderDevice->sendVertex(C + (X + Y) * r);
	renderDevice->setTexCoord(0, G3D::Vector2(0, 1));
	renderDevice->sendVertex(C + (X - Y) * r);
	renderDevice->setTexCoord(0, G3D::Vector2(1, 1));
	renderDevice->sendVertex(C + (-X - Y) * r);
	renderDevice->setTexCoord(0, G3D::Vector2(1, 0));
	renderDevice->sendVertex(C + (-X + Y) * r);
	renderDevice->endPrimitive(draw, sampleDepth);
}

void G3DSky::hackProjectionMatrix(G3DRenderDevice* renderDevice)
{
	G3D::Matrix4 P = renderDevice->getProjectionMatrix();

	P[2][0] = 0;
	P[2][1] = 0;
	P[2][2] = -0.5;
	P[2][3] = 0;

	renderDevice->setProjectionMatrix(P);
}

void G3DSky::vertex(G3DRenderDevice* renderDevice, float x, float y, float z) const
{
	const double w = 0;

	renderDevice->setNormal(G3D::Vector3(x, y, z));

	renderDevice->sendVertex(G3D::Vector4(x, y, z, w));
}

void G3DSky::renderBox(G3DRenderDevice* renderDevice) const
{
	renderDevice->pushState();

	renderDevice->setTexture(0, cubeMap);

	G3D::CoordinateFrame cframe = renderDevice->getCameraToWorldMatrix();
	cframe.translation = G3D::Vector3::zero();
	renderDevice->setTextureMatrix(0, cframe);

	Gpu::Draw draw;
	draw.pipeline = pipeline(renderDevice, boxVertex, boxFragment);

	float s = 1;
	renderDevice->beginPrimitive(G3DRenderDevice::QUADS);
	vertex(renderDevice, -s, +s, -s);
	vertex(renderDevice, -s, -s, -s);
	vertex(renderDevice, +s, -s, -s);
	vertex(renderDevice, +s, +s, -s);
	renderDevice->endPrimitive(draw, false);

	renderDevice->beginPrimitive(G3DRenderDevice::QUADS);
	vertex(renderDevice, -s, +s, +s);
	vertex(renderDevice, -s, -s, +s);
	vertex(renderDevice, -s, -s, -s);
	vertex(renderDevice, -s, +s, -s);
	renderDevice->endPrimitive(draw, false);

	renderDevice->beginPrimitive(G3DRenderDevice::QUADS);
	vertex(renderDevice, +s, +s, +s);
	vertex(renderDevice, +s, -s, +s);
	vertex(renderDevice, -s, -s, +s);
	vertex(renderDevice, -s, +s, +s);
	renderDevice->endPrimitive(draw, false);

	renderDevice->beginPrimitive(G3DRenderDevice::QUADS);
	vertex(renderDevice, +s, +s, +s);
	vertex(renderDevice, +s, +s, -s);
	vertex(renderDevice, +s, -s, -s);
	vertex(renderDevice, +s, -s, +s);
	renderDevice->endPrimitive(draw, false);

	renderDevice->beginPrimitive(G3DRenderDevice::QUADS);
	vertex(renderDevice, +s, +s, +s);
	vertex(renderDevice, -s, +s, +s);
	vertex(renderDevice, -s, +s, -s);
	vertex(renderDevice, +s, +s, -s);
	renderDevice->endPrimitive(draw, false);

	renderDevice->beginPrimitive(G3DRenderDevice::QUADS);
	vertex(renderDevice, +s, -s, -s);
	vertex(renderDevice, -s, -s, -s);
	vertex(renderDevice, -s, -s, +s);
	vertex(renderDevice, +s, -s, +s);
	renderDevice->endPrimitive(draw, false);

	renderDevice->popState();
}

void G3DSky::setNumStars(int numStars)
{
	if (numStars != star.size()) {
		star.resize(numStars);
		starIntensity.resize(star.size());
		for (int i = star.size() - 1; i >= 0; --i) {
			star[i] = G3D::Vector4(G3D::Vector3::random(), 0);
			starIntensity[i] = G3D::square(G3D::uniformRandom()) + .3f;
		}

		sendStars();
	}
}

void G3DSky::render(G3DRenderDevice* renderDevice, const G3D::LightingParameters& lighting)
{
	debugAssert(renderDevice != nullptr);

	renderDevice->pushState();
	hackProjectionMatrix(renderDevice);

	G3D::CoordinateFrame matrix(G3D::Vector3::zero());
	matrix.rotation = renderDevice->getCameraToWorldMatrix().rotation;
	renderDevice->setCameraToWorldMatrix(matrix);
	renderDevice->setObjectToWorldMatrix(G3D::CoordinateFrame());

	renderDevice->setColor(lighting.skyAmbient * renderDevice->getBrightScale());
	renderDevice->setCullFace(G3DRenderDevice::CULL_BACK);
	renderDevice->disableDepthWrite();
	renderDevice->setDepthTest(G3DRenderDevice::DEPTH_ALWAYS_PASS);

	renderDevice->resetTextureUnit(0);
	renderBox(renderDevice);

	if (drawCelestialBodies) {
		drawMoonAndStars(renderDevice, lighting);

		drawSun(renderDevice, lighting);
	}

	renderDevice->popState();
}

void G3DSky::drawMoonAndStars(G3DRenderDevice* renderDevice, const G3D::LightingParameters& lighting)
{
	G3D::Vector3 moonPosition = lighting.physicallyCorrect ? lighting.trueMoonPosition : lighting.moonPosition;

	G3D::Vector4 L(moonPosition, 0);
	G3D::Vector3 LcrossZ = moonPosition.cross(G3D::Vector3::unitZ()).direction();
	G3D::Vector4 X(LcrossZ, 0);
	G3D::Vector4 Y(moonPosition.cross(LcrossZ), 0);

	if (lighting.moonPosition.y > -0.3f) {
		float k = (3.001 - G3D::square(lighting.skyAmbient.length()));
		float s = k;
		k *= renderDevice->getBrightScale();
		renderDevice->pushState();
		renderDevice->setObjectToWorldMatrix(
			(lighting.physicallyCorrect ? lighting.trueStarFrame : lighting.starFrame)
		);
		renderDevice->setBlendFunc(G3DRenderDevice::BLEND_SRC_ALPHA, G3DRenderDevice::BLEND_ONE);

		if (starBuffer) {
			Gpu::PipelineDesc pipelineDesc = renderDevice->currentPipelineDesc();
			pipelineDesc.vertex = starVertex;
			pipelineDesc.fragment = starFragment;
			pipelineDesc.cull = Gpu::Cull::None;
			pipelineDesc.layout.attributes[0] = {0, 0, Gpu::AttributeFormat::Float4, 0};
			pipelineDesc.layout.attributeCount = 1;
			pipelineDesc.layout.streams[0] = {sizeof(StarVertex), true};
			pipelineDesc.layout.streamCount = 1;

			Gpu::Draw draw;
			draw.pipeline = renderDevice->pipeline(pipelineDesc);
			draw.vertexBuffers[0] = starBuffer;
			draw.count = starCornerCount;
			draw.instances = star.size();
			draw.sharedBlock = skyBlock(renderDevice, lighting.emissiveScale, s, k, Occlusion::None, nullptr, nullptr);
			draw.drawBlock = renderDevice->objectBlock();
			draw.stencilReference = (uint32_t) renderDevice->glStencilReference;
			renderDevice->submit(draw, false);
		}

		renderDevice->popState();
	}

	renderDevice->setTexture(0, moon);
	renderDevice->setBlendFunc(G3DRenderDevice::BLEND_SRC_ALPHA, G3DRenderDevice::BLEND_ONE_MINUS_SRC_ALPHA);
	renderDevice->setAlphaTest(G3DRenderDevice::ALPHA_GEQUAL, 0.05);
	drawCelestialSphere(
		renderDevice,
		L,
		X,
		Y,
		.06,
		G3D::Color4(lighting.emissiveScale, G3D::min(1.0f, G3D::max(0.0f, moonPosition.y * 4.0f)))
	);
}

void G3DSky::drawSun(G3DRenderDevice* renderDevice, const G3D::LightingParameters& lighting)
{
	G3D::Vector3 sunPosition = lighting.physicallyCorrect ? lighting.trueSunPosition : lighting.sunPosition;

	G3D::Vector4 L(sunPosition, 0);
	G3D::Vector3 LcrossZ = sunPosition.cross(G3D::Vector3::unitZ()).direction();
	G3D::Vector4 X(LcrossZ, 0);
	G3D::Vector4 Y(sunPosition.cross(LcrossZ), 0);

	renderDevice->setTexture(0, sun);
	renderDevice->setBlendFunc(G3DRenderDevice::BLEND_ONE, G3DRenderDevice::BLEND_ONE);
	G3D::Color3 c(lighting.emissiveScale * .8f);

	if (sunPosition.y < 0) {
		c *= G3D::max(0.0f, (sunPosition.y + 0.1f) * 10.0f);
	}

	drawCelestialSphere(renderDevice, L, X, Y, 0.12f, c);
}

void G3DSky::renderLensFlare(G3DRenderDevice* renderDevice, const G3D::LightingParameters& lighting)
{
	debugAssert(renderDevice != nullptr);

	if (!drawCelestialBodies) {
		return;
	}

	G3D::Vector3 sunPosition = lighting.physicallyCorrect ? lighting.trueSunPosition : lighting.sunPosition;

	if (sunPosition.y < -.1) {
		return;
	}

	renderDevice->pushState();

	G3D::CoordinateFrame camera = renderDevice->getCameraToWorldMatrix();
	G3D::CoordinateFrame matrix;
	matrix.rotation = camera.rotation;
	renderDevice->setCameraToWorldMatrix(matrix);
	renderDevice->setObjectToWorldMatrix(G3D::CoordinateFrame());

	renderDevice->setColor(lighting.skyAmbient);
	renderDevice->setCullFace(G3DRenderDevice::CULL_BACK);
	renderDevice->disableDepthWrite();
	renderDevice->setDepthTest(G3DRenderDevice::DEPTH_ALWAYS_PASS);
	renderDevice->resetTextureUnit(0);

	G3D::Vector4 pos = renderDevice->project(G3D::Vector4(sunPosition, 0));

	if (sunPosition.dot(camera.getLookVector()) > 0) {
		int sunColumn[sunSampleCount];
		int sunRow[sunSampleCount];

		for (int d = -1; d <= 1; ++d) {
			sunColumn[d + 1] = G3D::iRound(pos.x + d * 15.0);
			sunRow[d + 1] = G3D::iRound(pos.y + d * 15.0);
		}

		hackProjectionMatrix(renderDevice);

		renderDevice->setBlendFunc(G3DRenderDevice::BLEND_ONE, G3DRenderDevice::BLEND_ONE);

		float flareBrightness = sqrtf(G3D::max(sunPosition.y * 4.0f, 0.0f));

		G3D::Vector4 L(sunPosition, 0);
		G3D::Vector3 LcrossZ = sunPosition.cross(G3D::Vector3::unitZ()).direction();
		G3D::Vector4 X(LcrossZ, 0);
		G3D::Vector4 Y(sunPosition.cross(LcrossZ), 0);

		Gpu::Draw draw;
		draw.pipeline = pipeline(
			renderDevice,
			renderDevice->window().samples > 1 ? flareMultisampleVertex : flareVertex,
			renderDevice->modulateFragment
		);
		draw.textures[1] = {
			device.depthTexture(renderDevice->window().target),
			{.minify = Gpu::Filter::Nearest,
			 .magnify = Gpu::Filter::Nearest,
			 .addressU = Gpu::Address::Clamp,
			 .addressV = Gpu::Address::Clamp}
		};

		if ((sunPosition.x > 0) && (sunPosition.y >= -.1)) {
			renderDevice->setTexture(0, sunRays);
			draw.sharedBlock =
				skyBlock(renderDevice, G3D::Color3::white(), 0.0f, 0.0f, Occlusion::Attenuation, sunColumn, sunRow);

			G3D::Color4 col = G3D::Color4(1, 1, 1, 1) *
							  (0.4f * G3D::max(0.0f, G3D::min(1.0f, 1.0f - sunPosition.y * 2.0f / sqrtf(2.0f))));
			drawCelestialSphere(renderDevice, L, X, Y, 0.6, col, draw, true);
		}

		renderDevice->setTexture(0, sun);
		draw.sharedBlock =
			skyBlock(renderDevice, G3D::Color3::white(), 0.0f, 0.0f, Occlusion::Fraction, sunColumn, sunRow);
		drawCelestialSphere(renderDevice, L, X, Y, .13f, lighting.emissiveScale * .5f, draw, true);

		G3D::Vector4 C(camera.getLookVector(), 0);
		static const double position[] = {.5, .5, -.25, -.75, .45, .6, -.5, -.1, .55, -1.5, -2, 1};
		static const double size[] = {.12, .05, .02, .02, .02, .02, .01, .01, .01, .01, .01, 0.05};
		static const G3D::Color3 color[] = {
			G3D::Color3(6, 4, 0) / 255,
			G3D::Color3(6, 4, 0) / 255,
			G3D::Color3(0, 12, 0) / 255,
			G3D::Color3(0, 12, 0) / 255,
			G3D::Color3(0, 12, 0) / 255,
			G3D::Color3(0, 12, 0) / 255,
			G3D::Color3(10, 0, 0) / 255,
			G3D::Color3(0, 12, 0) / 255,
			G3D::Color3(10, 0, 0) / 255,
			G3D::Color3::fromARGB(0x192125) / 10,
			G3D::Color3::fromARGB(0x1F2B1D) / 10,
			G3D::Color3::fromARGB(0x1F2B1D) / 10
		};
		int numFlares = 12;

		renderDevice->setTexture(0, disk);
		draw.sharedBlock = skyBlock(renderDevice, G3D::Color3::white(), 0.0f, 0.0f, Occlusion::None, sunColumn, sunRow);
		for (int i = 0; i < numFlares; ++i) {
			drawCelestialSphere(
				renderDevice,
				C + (C - L) * (float) position[i],
				X,
				Y,
				(float) size[i],
				G3D::Color4(color[i] * lighting.emissiveScale * flareBrightness, 1),
				draw,
				true
			);
		}
	}

	renderDevice->popState();
}

} // namespace RBX::Render
