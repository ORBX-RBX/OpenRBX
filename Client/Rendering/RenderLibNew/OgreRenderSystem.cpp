#include "renderlibnew/OgreRenderSystem.h"

#include "renderlibnew/OgreGpuProgram.h"
#include "renderlibnew/OgreGpuProgramManager.h"
#include "renderlibnew/OgreHardwareBufferManager.h"
#include "renderlibnew/OgreHardwareIndexBuffer.h"
#include "renderlibnew/OgreHardwareVertexBuffer.h"
#include "renderlibnew/OgreRenderWindow.h"
#include "renderlibnew/OgreTexture.h"
#include "renderlibnew/OgreTextureManager.h"

#include <OgreException.h>
#include <OgreFrustum.h>
#include <OgreLight.h>
#include <OgreLogManager.h>
#include <OgreMatrix3.h>
#include <OgreStringConverter.h>
#include <OgreViewport.h>
#include <SDL3/SDL_video.h>
#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <iterator>
#include <set>
#include <shaders/fragmentFixedFunction.h>
#include <shaders/vertexFixedFunction.h>
#include <sstream>

namespace RBX::Render {

namespace {

constexpr uint32_t D3DTOP_DISABLE = 1;
constexpr uint32_t D3DTOP_SELECTARG1 = 2;
constexpr uint32_t D3DTOP_SELECTARG2 = 3;
constexpr uint32_t D3DTOP_MODULATE = 4;
constexpr uint32_t D3DTOP_MODULATE2X = 5;
constexpr uint32_t D3DTOP_MODULATE4X = 6;
constexpr uint32_t D3DTOP_ADD = 7;
constexpr uint32_t D3DTOP_ADDSIGNED = 8;
constexpr uint32_t D3DTOP_SUBTRACT = 10;
constexpr uint32_t D3DTOP_ADDSMOOTH = 11;
constexpr uint32_t D3DTOP_BLENDDIFFUSEALPHA = 12;
constexpr uint32_t D3DTOP_BLENDTEXTUREALPHA = 13;
constexpr uint32_t D3DTOP_BLENDFACTORALPHA = 14;
constexpr uint32_t D3DTOP_BLENDCURRENTALPHA = 16;
constexpr uint32_t D3DTOP_DOTPRODUCT3 = 24;
constexpr uint32_t D3DTOP_LERP = 26;

constexpr uint32_t D3DTA_DIFFUSE = 0;
constexpr uint32_t D3DTA_CURRENT = 1;
constexpr uint32_t D3DTA_TEXTURE = 2;
constexpr uint32_t D3DTA_SPECULAR = 4;
constexpr uint32_t D3DTA_CONSTANT = 6;

constexpr uint32_t D3DTSS_TCI_PASSTHRU = 0x00000;
constexpr uint32_t D3DTSS_TCI_CAMERASPACENORMAL = 0x10000;
constexpr uint32_t D3DTSS_TCI_CAMERASPACEPOSITION = 0x20000;
constexpr uint32_t D3DTSS_TCI_CAMERASPACEREFLECTIONVECTOR = 0x30000;
constexpr uint32_t D3DTSS_TCI_SPHEREMAP = 0x40000;

constexpr uint32_t D3DTTFF_DISABLE = 0;
constexpr uint32_t D3DTTFF_COUNT2 = 2;
constexpr uint32_t D3DTTFF_COUNT3 = 3;
constexpr uint32_t D3DTTFF_COUNT4 = 4;
constexpr uint32_t D3DTTFF_PROJECTED = 256;

constexpr uint32_t D3DCULL_NONE = 1;
constexpr uint32_t D3DCULL_CW = 2;
constexpr uint32_t D3DCULL_CCW = 3;

constexpr uint32_t D3DMCS_MATERIAL = 0;
constexpr uint32_t D3DMCS_COLOR1 = 1;
constexpr uint32_t D3DMCS_COLOR2 = 2;

constexpr uint32_t D3DLIGHT_POINT = 1;
constexpr uint32_t D3DLIGHT_SPOT = 2;
constexpr uint32_t D3DLIGHT_DIRECTIONAL = 3;

constexpr uint32_t D3DTADDRESS_WRAP = 1;
constexpr uint32_t D3DTADDRESS_MIRROR = 2;
constexpr uint32_t D3DTADDRESS_CLAMP = 3;
constexpr uint32_t D3DTADDRESS_BORDER = 4;

constexpr uint32_t D3DTEXF_NONE = 0;
constexpr uint32_t D3DTEXF_POINT = 1;
constexpr uint32_t D3DTEXF_LINEAR = 2;
constexpr uint32_t D3DTEXF_ANISOTROPIC = 3;

constexpr uint32_t lightingFlag = 1;
constexpr uint32_t normalizeFlag = 2;
constexpr uint32_t colorVertexFlag = 4;
constexpr uint32_t specularFlag = 8;
constexpr uint32_t diffuseFlag = 32;
constexpr uint32_t specularColorFlag = 64;

constexpr uint32_t sourceShift = 2;

constexpr uint32_t anisotropyLimit = 16;
constexpr float depthBiasScale = 16777216.0f;
constexpr float maxPointSize = 8192.0f;

struct LightBlock
{
	float position[3];
	float range;
	float direction[3];
	uint32_t type;
	float diffuse[4];
	float specular[4];
	float attenuation[3];
	float falloff;
	float spot[2];
	uint32_t padding[2];
};

struct SceneBlock
{
	float projection[16];
	float ambient[4];
	float pixelOffset[2];
	uint32_t lightCount;
	uint32_t padding;
	LightBlock lights[OgreRenderSystem::MAX_LIGHTS];
};

struct ObjectBlock
{
	float worldView[16];
	float diffuse[4];
	float ambient[4];
	float specular[4];
	float emissive[4];
	float power;
	float pointSize;
	uint32_t flags;
	uint32_t sources;
	uint32_t colorStage[2][4];
	uint32_t alphaStage[2][4];
	uint32_t coordStage[2][4];
	float constant[2][4];
	float textureFactor[4];
	float textureMatrix[2][16];
	uint32_t alphaFunction;
	uint32_t alphaReference;
};

struct ProgramBlock
{
	float constant[OgreRenderSystem::programConstantCount][4];
	float pixelOffset[2];
	uint32_t padding[2];
};

static_assert(sizeof(SceneBlock) <= Gpu::sharedBlockSize);
static_assert(sizeof(ProgramBlock) <= Gpu::sharedBlockSize);
static_assert(sizeof(ObjectBlock) <= Gpu::drawBlockSize);

struct Defaults
{
	float zero[3];
	uint32_t diffuse;
	uint32_t specular;
};

uint8_t truncateChannel(float value)
{
	return static_cast<uint8_t>(static_cast<int64_t>(value * 255.0f));
}

uint8_t roundChannel(float value)
{
	return value >= 1.0f ? 0xff : value <= 0.0f ? 0x00 : static_cast<uint8_t>(value * 255.0f + 0.5f);
}

uint32_t packTruncated(float r, float g, float b, float a)
{
	return uint32_t(truncateChannel(a)) << 24 | uint32_t(truncateChannel(r)) << 16 | uint32_t(truncateChannel(g)) << 8 |
		   truncateChannel(b);
}

uint32_t packRounded(float r, float g, float b, float a)
{
	return uint32_t(roundChannel(a)) << 24 | uint32_t(roundChannel(r)) << 16 | uint32_t(roundChannel(g)) << 8 |
		   roundChannel(b);
}

void unpack(uint32_t color, float out[4])
{
	out[0] = float((color >> 16) & 0xff) / 255.0f;
	out[1] = float((color >> 8) & 0xff) / 255.0f;
	out[2] = float(color & 0xff) / 255.0f;
	out[3] = float(color >> 24) / 255.0f;
}

void store(const Ogre::ColourValue& colour, float out[4])
{
	out[0] = colour.r;
	out[1] = colour.g;
	out[2] = colour.b;
	out[3] = colour.a;
}

void store(const Ogre::Matrix4& matrix, float out[16])
{
	for (int row = 0; row < 4; row++) {
		for (int column = 0; column < 4; column++) {
			out[row * 4 + column] = matrix[row][column];
		}
	}
}

Gpu::Compare toCompare(Ogre::CompareFunction function)
{
	switch (function) {
	case Ogre::CMPF_ALWAYS_FAIL:
		return Gpu::Compare::Never;
	case Ogre::CMPF_LESS:
		return Gpu::Compare::Less;
	case Ogre::CMPF_LESS_EQUAL:
		return Gpu::Compare::LessEqual;
	case Ogre::CMPF_EQUAL:
		return Gpu::Compare::Equal;
	case Ogre::CMPF_NOT_EQUAL:
		return Gpu::Compare::NotEqual;
	case Ogre::CMPF_GREATER_EQUAL:
		return Gpu::Compare::GreaterEqual;
	case Ogre::CMPF_GREATER:
		return Gpu::Compare::Greater;
	default:
		return Gpu::Compare::Always;
	}
}

Gpu::BlendFactor toBlendFactor(Ogre::SceneBlendFactor factor)
{
	switch (factor) {
	case Ogre::SBF_ZERO:
		return Gpu::BlendFactor::Zero;
	case Ogre::SBF_DEST_COLOUR:
		return Gpu::BlendFactor::DestinationColor;
	case Ogre::SBF_SOURCE_COLOUR:
		return Gpu::BlendFactor::SourceColor;
	case Ogre::SBF_ONE_MINUS_DEST_COLOUR:
		return Gpu::BlendFactor::InverseDestinationColor;
	case Ogre::SBF_ONE_MINUS_SOURCE_COLOUR:
		return Gpu::BlendFactor::InverseSourceColor;
	case Ogre::SBF_DEST_ALPHA:
		return Gpu::BlendFactor::DestinationAlpha;
	case Ogre::SBF_SOURCE_ALPHA:
		return Gpu::BlendFactor::SourceAlpha;
	case Ogre::SBF_ONE_MINUS_DEST_ALPHA:
		return Gpu::BlendFactor::InverseDestinationAlpha;
	case Ogre::SBF_ONE_MINUS_SOURCE_ALPHA:
		return Gpu::BlendFactor::InverseSourceAlpha;
	default:
		return Gpu::BlendFactor::One;
	}
}

Gpu::StencilOperation toStencilOperation(Ogre::StencilOperation operation, bool invert)
{
	switch (operation) {
	case Ogre::SOP_ZERO:
		return Gpu::StencilOperation::Zero;
	case Ogre::SOP_REPLACE:
		return Gpu::StencilOperation::Replace;
	case Ogre::SOP_INCREMENT:
		return invert ? Gpu::StencilOperation::DecrementClamp : Gpu::StencilOperation::IncrementClamp;
	case Ogre::SOP_DECREMENT:
		return invert ? Gpu::StencilOperation::IncrementClamp : Gpu::StencilOperation::DecrementClamp;
	case Ogre::SOP_INCREMENT_WRAP:
		return invert ? Gpu::StencilOperation::DecrementWrap : Gpu::StencilOperation::IncrementWrap;
	case Ogre::SOP_DECREMENT_WRAP:
		return invert ? Gpu::StencilOperation::IncrementWrap : Gpu::StencilOperation::DecrementWrap;
	case Ogre::SOP_INVERT:
		return Gpu::StencilOperation::Invert;
	default:
		return Gpu::StencilOperation::Keep;
	}
}

uint32_t toTextureOp(Ogre::LayerBlendOperationEx operation)
{
	switch (operation) {
	case Ogre::LBX_SOURCE1:
		return D3DTOP_SELECTARG1;
	case Ogre::LBX_SOURCE2:
		return D3DTOP_SELECTARG2;
	case Ogre::LBX_MODULATE:
		return D3DTOP_MODULATE;
	case Ogre::LBX_MODULATE_X2:
		return D3DTOP_MODULATE2X;
	case Ogre::LBX_MODULATE_X4:
		return D3DTOP_MODULATE4X;
	case Ogre::LBX_ADD:
		return D3DTOP_ADD;
	case Ogre::LBX_ADD_SIGNED:
		return D3DTOP_ADDSIGNED;
	case Ogre::LBX_ADD_SMOOTH:
		return D3DTOP_ADDSMOOTH;
	case Ogre::LBX_SUBTRACT:
		return D3DTOP_SUBTRACT;
	case Ogre::LBX_BLEND_DIFFUSE_ALPHA:
		return D3DTOP_BLENDDIFFUSEALPHA;
	case Ogre::LBX_BLEND_TEXTURE_ALPHA:
		return D3DTOP_BLENDTEXTUREALPHA;
	case Ogre::LBX_BLEND_CURRENT_ALPHA:
		return D3DTOP_BLENDCURRENTALPHA;
	case Ogre::LBX_BLEND_MANUAL:
		return D3DTOP_BLENDFACTORALPHA;
	case Ogre::LBX_DOTPRODUCT:
		return D3DTOP_DOTPRODUCT3;
	case Ogre::LBX_BLEND_DIFFUSE_COLOUR:
		return D3DTOP_LERP;
	default:
		return 0;
	}
}

uint32_t toTextureArgument(Ogre::LayerBlendSource source)
{
	switch (source) {
	case Ogre::LBS_CURRENT:
		return D3DTA_CURRENT;
	case Ogre::LBS_TEXTURE:
		return D3DTA_TEXTURE;
	case Ogre::LBS_DIFFUSE:
		return D3DTA_DIFFUSE;
	case Ogre::LBS_SPECULAR:
		return D3DTA_SPECULAR;
	case Ogre::LBS_MANUAL:
		return D3DTA_CONSTANT;
	default:
		return 0;
	}
}

uint32_t toTexCoordIndex(Ogre::TexCoordCalcMethod method)
{
	switch (method) {
	case Ogre::TEXCALC_ENVIRONMENT_MAP_REFLECTION:
		return D3DTSS_TCI_CAMERASPACEREFLECTIONVECTOR;
	case Ogre::TEXCALC_ENVIRONMENT_MAP_PLANAR:
	case Ogre::TEXCALC_ENVIRONMENT_MAP:
		return D3DTSS_TCI_SPHEREMAP;
	case Ogre::TEXCALC_ENVIRONMENT_MAP_NORMAL:
		return D3DTSS_TCI_CAMERASPACENORMAL;
	case Ogre::TEXCALC_PROJECTIVE_TEXTURE:
		return D3DTSS_TCI_CAMERASPACEPOSITION;
	default:
		return D3DTSS_TCI_PASSTHRU;
	}
}

uint32_t toTextureAddress(Ogre::TextureUnitState::TextureAddressingMode mode)
{
	switch (mode) {
	case Ogre::TextureUnitState::TAM_MIRROR:
		return D3DTADDRESS_MIRROR;
	case Ogre::TextureUnitState::TAM_CLAMP:
		return D3DTADDRESS_CLAMP;
	case Ogre::TextureUnitState::TAM_BORDER:
		return D3DTADDRESS_BORDER;
	default:
		return D3DTADDRESS_WRAP;
	}
}

uint32_t toTextureFilter(Ogre::FilterType type, Ogre::FilterOptions filter)
{
	switch (type) {
	case Ogre::FT_MIN:
	case Ogre::FT_MAG:
		switch (filter) {
		case Ogre::FO_ANISOTROPIC:
			return D3DTEXF_ANISOTROPIC;
		case Ogre::FO_LINEAR:
			return D3DTEXF_LINEAR;
		default:
			return D3DTEXF_POINT;
		}
	default:
		switch (filter) {
		case Ogre::FO_ANISOTROPIC:
		case Ogre::FO_LINEAR:
			return D3DTEXF_LINEAR;
		case Ogre::FO_POINT:
			return D3DTEXF_POINT;
		default:
			return D3DTEXF_NONE;
		}
	}
}

Gpu::Address toAddress(uint32_t address)
{
	switch (address) {
	case D3DTADDRESS_MIRROR:
		return Gpu::Address::Mirror;
	case D3DTADDRESS_CLAMP:
		return Gpu::Address::Clamp;
	case D3DTADDRESS_BORDER:
		return Gpu::Address::Border;
	default:
		return Gpu::Address::Repeat;
	}
}

Gpu::Border toBorder(uint32_t color)
{
	switch (color) {
	case 0x00000000:
		return Gpu::Border::Transparent;
	case 0xff000000:
		return Gpu::Border::OpaqueBlack;
	case 0xffffffff:
		return Gpu::Border::OpaqueWhite;
	default:
		OGRE_EXCEPT(
			Ogre::Exception::ERR_NOT_IMPLEMENTED,
			"Border colour " + Ogre::StringConverter::toString(color) + " is not supported",
			"OgreRenderSystem::_render"
		);
	}
}

constexpr int positionLocation = 0;
constexpr int normalLocation = 1;
constexpr int diffuseLocation = 2;
constexpr int specularLocation = 3;
constexpr int texCoordLocation = 4;
constexpr int locationCount = 6;

int toLocation(const Ogre::VertexElement& element)
{
	switch (element.getSemantic()) {
	case Ogre::VES_POSITION:
		return positionLocation;
	case Ogre::VES_NORMAL:
		return normalLocation;
	case Ogre::VES_DIFFUSE:
		return diffuseLocation;
	case Ogre::VES_SPECULAR:
		return specularLocation;
	case Ogre::VES_TEXTURE_COORDINATES: {
		const int location = texCoordLocation + element.getIndex();
		return location < locationCount ? location : -1;
	}
	default:
		return -1;
	}
}

Gpu::AttributeFormat toFormat(Ogre::VertexElementType type)
{
	switch (type) {
	case Ogre::VET_FLOAT1:
		return Gpu::AttributeFormat::Float1;
	case Ogre::VET_FLOAT2:
		return Gpu::AttributeFormat::Float2;
	case Ogre::VET_FLOAT3:
		return Gpu::AttributeFormat::Float3;
	case Ogre::VET_FLOAT4:
		return Gpu::AttributeFormat::Float4;
	case Ogre::VET_COLOUR:
	case Ogre::VET_COLOUR_ARGB:
	case Ogre::VET_COLOUR_ABGR:
		return Gpu::AttributeFormat::Unorm8x4;
	default:
		OGRE_EXCEPT(
			Ogre::Exception::ERR_NOT_IMPLEMENTED,
			"Vertex element type " + Ogre::StringConverter::toString(type) + " is not supported",
			"OgreRenderSystem::_render"
		);
	}
}

uint32_t componentCount(Ogre::VertexElementType type)
{
	switch (type) {
	case Ogre::VET_FLOAT1:
		return 1;
	case Ogre::VET_FLOAT3:
		return 3;
	case Ogre::VET_FLOAT4:
		return 4;
	default:
		return 2;
	}
}

} // namespace

OgreRenderSystem::OgreRenderSystem(Gpu::Device& device) : device(device)
{
	Ogre::LogManager::getSingleton().logMessage("Gpu : " + getName() + " created.");

	for (size_t i = 0; i < Gpu::maxTextures; i++) {
		stages[i].colorOp = i == 0 ? D3DTOP_MODULATE : D3DTOP_DISABLE;
		stages[i].colorArg1 = D3DTA_TEXTURE;
		stages[i].colorArg2 = D3DTA_CURRENT;
		stages[i].colorArg0 = D3DTA_CURRENT;
		stages[i].alphaOp = i == 0 ? D3DTOP_SELECTARG1 : D3DTOP_DISABLE;
		stages[i].alphaArg1 = D3DTA_TEXTURE;
		stages[i].alphaArg2 = D3DTA_CURRENT;
		stages[i].alphaArg0 = D3DTA_CURRENT;
		stages[i].texCoordIndex = static_cast<uint32_t>(i);
		stages[i].addressU = D3DTADDRESS_WRAP;
		stages[i].addressV = D3DTADDRESS_WRAP;
		stages[i].magFilter = D3DTEXF_POINT;
		stages[i].minFilter = D3DTEXF_POINT;
		stages[i].mipFilter = D3DTEXF_NONE;
	}
	state.ambientSource = D3DMCS_MATERIAL;
	state.diffuseSource = D3DMCS_COLOR1;
	state.specularSource = D3DMCS_COLOR2;
	state.emissiveSource = D3DMCS_MATERIAL;
	state.cullMode = D3DCULL_CCW;

	initConfigOptions();

	mEventNames.push_back("DeviceLost");
	mEventNames.push_back("DeviceRestored");
}

OgreRenderSystem::~OgreRenderSystem()
{
	shutdown();
	Ogre::LogManager::getSingleton().logMessage("Gpu : " + getName() + " destroyed.");
}

const Ogre::String& OgreRenderSystem::getName() const
{
	static Ogre::String name("Gpu Rendering Subsystem");
	return name;
}

void OgreRenderSystem::initConfigOptions()
{
	Ogre::ConfigOption renderingDevice;
	renderingDevice.name = "Rendering Device";
	renderingDevice.currentValue = device.adapter().renderer;
	renderingDevice.possibleValues.push_back(renderingDevice.currentValue);
	renderingDevice.immutable = false;

	Ogre::ConfigOption videoMode;
	videoMode.name = "Video Mode";
	videoMode.currentValue = "800 x 600 @ 32-bit colour";
	videoMode.immutable = false;
	std::set<std::pair<int, int>> sizes;
	if (SDL_DisplayID display = SDL_GetPrimaryDisplay()) {
		int count = 0;
		if (SDL_DisplayMode** modes = SDL_GetFullscreenDisplayModes(display, &count)) {
			for (int i = 0; i < count; i++) {
				sizes.insert({modes[i]->w, modes[i]->h});
			}
			SDL_free(modes);
		}
	}
	for (const auto& [width, height] : sizes) {
		videoMode.possibleValues.push_back(
			Ogre::StringConverter::toString(width) + " x " + Ogre::StringConverter::toString(height) +
			" @ 32-bit colour"
		);
	}

	Ogre::ConfigOption fullScreen;
	fullScreen.name = "Full Screen";
	fullScreen.possibleValues.push_back("Yes");
	fullScreen.possibleValues.push_back("No");
	fullScreen.currentValue = "Yes";
	fullScreen.immutable = false;

	Ogre::ConfigOption vsync;
	vsync.name = "VSync";
	vsync.immutable = false;
	vsync.possibleValues.push_back("Yes");
	vsync.possibleValues.push_back("No");
	vsync.currentValue = "No";

	Ogre::ConfigOption antialiasing;
	antialiasing.name = "Anti aliasing";
	antialiasing.immutable = false;
	antialiasing.possibleValues.push_back("None");
	antialiasing.currentValue = "None";

	Ogre::ConfigOption floatingPoint;
	floatingPoint.name = "Floating-point mode";
	floatingPoint.currentValue = "Fastest";
	floatingPoint.possibleValues.push_back("Fastest");
	floatingPoint.possibleValues.push_back("Consistent");
	floatingPoint.immutable = false;

	options[renderingDevice.name] = renderingDevice;
	options[videoMode.name] = videoMode;
	options[fullScreen.name] = fullScreen;
	options[vsync.name] = vsync;
	options[antialiasing.name] = antialiasing;
	options[floatingPoint.name] = floatingPoint;

	refreshFSAAOptions();
}

void OgreRenderSystem::refreshFSAAOptions()
{
	Ogre::ConfigOption& antialiasing = options["Anti aliasing"];
	antialiasing.possibleValues.clear();
	antialiasing.possibleValues.push_back("None");

	const uint32_t counts = device.sampleCounts();
	uint32_t level = 0;
	for (uint32_t count = 2; count <= counts; count <<= 1) {
		if (counts & count) {
			antialiasing.possibleValues.push_back("NonMaskable " + Ogre::StringConverter::toString(++level));
		}
	}
	for (uint32_t count = 2; count < 17; count++) {
		if (std::has_single_bit(count) && (counts & count)) {
			antialiasing.possibleValues.push_back("Level " + Ogre::StringConverter::toString(count));
		}
	}

	if (std::find(antialiasing.possibleValues.begin(), antialiasing.possibleValues.end(), antialiasing.currentValue) ==
		antialiasing.possibleValues.end()) {
		antialiasing.currentValue = "None";
	}
}

Ogre::ConfigOptionMap& OgreRenderSystem::getConfigOptions()
{
	return options;
}

void OgreRenderSystem::setConfigOption(const Ogre::String& name, const Ogre::String& value)
{
	std::ostringstream str;
	str << "Gpu : RenderSystem Option: " << name << " = " << value;
	Ogre::LogManager::getSingleton().logMessage(str.str());

	bool viewModeChanged = false;

	Ogre::ConfigOptionMap::iterator it = options.find(name);
	if (it == options.end()) {
		OGRE_EXCEPT(
			Ogre::Exception::ERR_INVALIDPARAMS,
			"Option named '" + name + "' does not exist.",
			"OgreRenderSystem::setConfigOption"
		);
	}
	it->second.currentValue = value;

	if (name == "Full Screen") {
		it = options.find("Video Mode");
		if (it->second.currentValue.empty()) {
			it->second.currentValue = "800 x 600 @ 32-bit colour";
			viewModeChanged = true;
		}
	}

	if (name == "VSync") {
		mVSync = value == "Yes";
	}

	if (viewModeChanged || name == "Video Mode") {
		refreshFSAAOptions();
	}
}

Ogre::String OgreRenderSystem::validateConfigOptions()
{
	if (options["Video Mode"].currentValue.empty()) {
		return "A video mode must be selected.";
	}
	mVSync = options["VSync"].currentValue == "Yes";
	return Ogre::StringUtil::BLANK;
}

Ogre::RenderWindow* OgreRenderSystem::initialise(bool autoCreateWindow, const Ogre::String& windowTitle)
{
	Ogre::LogManager::getSingleton().logMessage("Gpu : Subsystem Initialising");

	if (autoCreateWindow) {
		OGRE_EXCEPT(
			Ogre::Exception::ERR_INVALIDPARAMS,
			"Windows are created by the client and passed by swapchain",
			"OgreRenderSystem::initialise"
		);
	}

	Ogre::LogManager::getSingleton().logMessage("***************************************");
	Ogre::LogManager::getSingleton().logMessage("*** Gpu : Subsystem Initialised OK ***");
	Ogre::LogManager::getSingleton().logMessage("***************************************");

	RenderSystem::initialise(autoCreateWindow);
	return nullptr;
}

void OgreRenderSystem::reinitialise()
{
	Ogre::LogManager::getSingleton().logMessage("Gpu : Reinitialising");
	shutdown();
	initialise(true);
}

void OgreRenderSystem::shutdown()
{
	flush();
	if (frameOpen) {
		device.endFrame();
		frameOpen = false;
	}

	RenderSystem::shutdown();
	primaryWindow = nullptr;
	if (defaults) {
		device.destroy(defaults);
		defaults = {};
	}
	basicStatesInitialised = false;
	Ogre::LogManager::getSingleton().logMessage("Gpu : Shutting down cleanly.");

	delete mTextureManager;
	mTextureManager = nullptr;
	delete hardwareBufferManager;
	hardwareBufferManager = nullptr;
	delete gpuProgramManager;
	gpuProgramManager = nullptr;
}

Ogre::RenderWindow* OgreRenderSystem::createRenderWindow(
	const Ogre::String& name,
	unsigned int width,
	unsigned int height,
	bool fullScreen,
	const Ogre::NameValuePairList* miscParams
)
{
	if (primaryWindow && primaryWindow->isFullScreen()) {
		OGRE_EXCEPT(
			Ogre::Exception::ERR_INVALIDPARAMS,
			"Cannot create secondary windows when the primary is full screen",
			"OgreRenderSystem::createRenderWindow"
		);
	}
	if (primaryWindow && fullScreen) {
		OGRE_EXCEPT(
			Ogre::Exception::ERR_INVALIDPARAMS,
			"Cannot create full screen secondary windows",
			"OgreRenderSystem::createRenderWindow"
		);
	}

	std::ostringstream ss;
	ss << "OgreRenderSystem::createRenderWindow \"" << name << "\", " << width << "x" << height << " ";
	ss << (fullScreen ? "fullscreen " : "windowed ");
	if (miscParams) {
		ss << " miscParams: ";
		for (const auto& [key, value] : *miscParams) {
			ss << key << "=" << value << " ";
		}
		Ogre::LogManager::getSingleton().logMessage(ss.str());
	}

	if (mRenderTargets.find(name) != mRenderTargets.end()) {
		OGRE_EXCEPT(
			Ogre::Exception::ERR_INTERNAL_ERROR,
			"A render target of the same name '" + name +
				"' already exists.  You cannot create a new win with "
				"this name.",
			"OgreRenderSystem::createRenderWindow"
		);
	}

	OgreRenderWindow* win = new OgreRenderWindow(*this);
	win->create(name, width, height, fullScreen, miscParams);
	attachRenderTarget(*win);

	if (!primaryWindow) {
		primaryWindow = win;

		fixedFunctionVertex =
			device.shader({::vertexFixedFunction, ::vertexFixedFunction_sizeInBytes / sizeof(uint32_t)});
		fixedFunctionFragment =
			device.shader({::fragmentFixedFunction, ::fragmentFixedFunction_sizeInBytes / sizeof(uint32_t)});

		Defaults values = {{0.0f, 0.0f, 0.0f}, 0xffffffff, 0};
		defaults = device.createBuffer(Gpu::BufferUsage::Vertex, std::as_bytes(std::span(&values, 1)));

		mTextureManager = new OgreTextureManager(*this);
		hardwareBufferManager = new OgreHardwareBufferManager(*this);
		gpuProgramManager = new OgreGpuProgramManager(*this);

		initCapabilities();
	}

	return win;
}

void OgreRenderSystem::initCapabilities()
{
	mCapabilities->setCapability(Ogre::RSC_HWSTENCIL);
	mCapabilities->setStencilBufferBitDepth(8);
	mCapabilities->setNumTextureUnits(Gpu::maxTextures);
	mCapabilities->setCapability(Ogre::RSC_ANISOTROPY);
	mCapabilities->setCapability(Ogre::RSC_AUTOMIPMAP);
	mCapabilities->setCapability(Ogre::RSC_BLENDING);
	mCapabilities->setCapability(Ogre::RSC_DOT3);
	mCapabilities->setCapability(Ogre::RSC_VBO);
	mCapabilities->setCapability(Ogre::RSC_SCISSOR_TEST);
	mCapabilities->setCapability(Ogre::RSC_TWO_SIDED_STENCIL);
	mCapabilities->setCapability(Ogre::RSC_STENCIL_WRAP);
	mCapabilities->setCapability(Ogre::RSC_NON_POWER_OF_2_TEXTURES);
	mCapabilities->setCapability(Ogre::RSC_HWRENDER_TO_TEXTURE);
	mCapabilities->setNumMultiRenderTargets(1);
	mCapabilities->setCapability(Ogre::RSC_POINT_SPRITES);
	mCapabilities->setCapability(Ogre::RSC_POINT_EXTENDED_PARAMETERS);
	mCapabilities->setMaxPointSize(maxPointSize);
	mCapabilities->setCapability(Ogre::RSC_MIPMAP_LOD_BIAS);

	mCapabilities->setMaxVertexProgramVersion("vs_1_1");
	mCapabilities->setVertexProgramConstantBoolCount(0);
	mCapabilities->setVertexProgramConstantIntCount(0);
	mCapabilities->setVertexProgramConstantFloatCount(static_cast<Ogre::ushort>(std::size(state.programConstants)));
	gpuProgramManager->_pushSyntaxCode("vs_1_1");
	mCapabilities->setCapability(Ogre::RSC_VERTEX_PROGRAM);
	mCapabilities->setCapability(Ogre::RSC_INFINITE_FAR_PLANE);

	if (Ogre::Log* log = Ogre::LogManager::getSingleton().getDefaultLog()) {
		mCapabilities->log(log);
	}
}

Ogre::MultiRenderTarget* OgreRenderSystem::createMultiRenderTarget(const Ogre::String& name)
{
	OGRE_EXCEPT(
		Ogre::Exception::ERR_NOT_IMPLEMENTED,
		"Multiple render targets are not supported",
		"OgreRenderSystem::createMultiRenderTarget"
	);
}

Ogre::HardwareOcclusionQuery* OgreRenderSystem::createHardwareOcclusionQuery()
{
	OGRE_EXCEPT(
		Ogre::Exception::ERR_NOT_IMPLEMENTED,
		"Hardware occlusion queries are not supported",
		"OgreRenderSystem::createHardwareOcclusionQuery"
	);
}

Ogre::String OgreRenderSystem::getErrorDescription(long errorNumber) const
{
	return Ogre::StringConverter::toString(errorNumber);
}

Ogre::VertexElementType OgreRenderSystem::getColourVertexElementType() const
{
	return Ogre::VET_COLOUR_ARGB;
}

void OgreRenderSystem::_convertProjectionMatrix(const Ogre::Matrix4& matrix, Ogre::Matrix4& dest, bool forGpuProgram)
{
	dest = matrix;

	dest[2][0] = (dest[2][0] + dest[3][0]) / 2;
	dest[2][1] = (dest[2][1] + dest[3][1]) / 2;
	dest[2][2] = (dest[2][2] + dest[3][2]) / 2;
	dest[2][3] = (dest[2][3] + dest[3][3]) / 2;

	if (!forGpuProgram) {
		dest[0][2] = -dest[0][2];
		dest[1][2] = -dest[1][2];
		dest[2][2] = -dest[2][2];
		dest[3][2] = -dest[3][2];
	}
}

void OgreRenderSystem::_makeProjectionMatrix(
	const Ogre::Radian& fovy,
	Ogre::Real aspect,
	Ogre::Real nearPlane,
	Ogre::Real farPlane,
	Ogre::Matrix4& dest,
	bool forGpuProgram
)
{
	Ogre::Radian theta(fovy * 0.5);
	Ogre::Real h = 1 / Ogre::Math::Tan(theta);
	Ogre::Real w = h / aspect;
	Ogre::Real q;
	Ogre::Real qn;
	if (farPlane == 0) {
		q = 1 - Ogre::Frustum::INFINITE_FAR_PLANE_ADJUST;
		qn = nearPlane * (Ogre::Frustum::INFINITE_FAR_PLANE_ADJUST - 1);
	}
	else {
		q = farPlane / (farPlane - nearPlane);
		qn = -q * nearPlane;
	}

	dest = Ogre::Matrix4::ZERO;
	dest[0][0] = w;
	dest[1][1] = h;

	if (forGpuProgram) {
		dest[2][2] = -q;
		dest[3][2] = -1.0f;
	}
	else {
		dest[2][2] = q;
		dest[3][2] = 1.0f;
	}

	dest[2][3] = qn;
}

void OgreRenderSystem::_makeProjectionMatrix(
	Ogre::Real left,
	Ogre::Real right,
	Ogre::Real bottom,
	Ogre::Real top,
	Ogre::Real nearPlane,
	Ogre::Real farPlane,
	Ogre::Matrix4& dest,
	bool forGpuProgram
)
{
	if (!forGpuProgram) {
		Ogre::Real offsetX = left + right;
		Ogre::Real offsetY = top + bottom;

		left -= offsetX;
		right -= offsetX;
		top -= offsetY;
		bottom -= offsetY;
	}

	Ogre::Real width = right - left;
	Ogre::Real height = top - bottom;
	Ogre::Real q;
	Ogre::Real qn;
	if (farPlane == 0) {
		q = 1 - Ogre::Frustum::INFINITE_FAR_PLANE_ADJUST;
		qn = nearPlane * (Ogre::Frustum::INFINITE_FAR_PLANE_ADJUST - 1);
	}
	else {
		q = farPlane / (farPlane - nearPlane);
		qn = -q * nearPlane;
	}
	dest = Ogre::Matrix4::ZERO;
	dest[0][0] = 2 * nearPlane / width;
	dest[0][2] = (right + left) / width;
	dest[1][1] = 2 * nearPlane / height;
	dest[1][2] = (top + bottom) / height;
	if (forGpuProgram) {
		dest[2][2] = -q;
		dest[3][2] = -1.0f;
	}
	else {
		dest[2][2] = q;
		dest[3][2] = 1.0f;
	}
	dest[2][3] = qn;
}

void OgreRenderSystem::_makeOrthoMatrix(
	const Ogre::Radian& fovy,
	Ogre::Real aspect,
	Ogre::Real nearPlane,
	Ogre::Real farPlane,
	Ogre::Matrix4& dest,
	bool forGpuProgram
)
{
	Ogre::Radian thetaY(fovy / 2.0f);
	Ogre::Real tanThetaY = Ogre::Math::Tan(thetaY);

	Ogre::Real tanThetaX = tanThetaY * aspect;
	Ogre::Real half_w = tanThetaX * nearPlane;
	Ogre::Real half_h = tanThetaY * nearPlane;
	Ogre::Real iw = 1.0 / half_w;
	Ogre::Real ih = 1.0 / half_h;
	Ogre::Real q;
	if (farPlane == 0) {
		q = 0;
	}
	else {
		q = 1.0 / (farPlane - nearPlane);
	}

	dest = Ogre::Matrix4::ZERO;
	dest[0][0] = iw;
	dest[1][1] = ih;
	dest[2][2] = q;
	dest[2][3] = -nearPlane / (farPlane - nearPlane);
	dest[3][3] = 1;

	if (forGpuProgram) {
		dest[2][2] = -dest[2][2];
	}
}

void OgreRenderSystem::_applyObliqueDepthProjection(Ogre::Matrix4& matrix, const Ogre::Plane& plane, bool forGpuProgram)
{
	Ogre::Vector4 q;
	q.x = Ogre::Math::Sign(plane.normal.x) / matrix[0][0];
	q.y = Ogre::Math::Sign(plane.normal.y) / matrix[1][1];
	q.z = 1.0F;
	if (forGpuProgram) {
		q.w = (1.0F - matrix[2][2]) / matrix[2][3];
	}
	else {
		q.w = (1.0F + matrix[2][2]) / matrix[2][3];
	}

	Ogre::Vector4 clipPlane4d(plane.normal.x, plane.normal.y, plane.normal.z, plane.d);
	Ogre::Vector4 c = clipPlane4d * (1.0F / (clipPlane4d.dotProduct(q)));

	matrix[2][0] = c.x;
	matrix[2][1] = c.y;
	if (forGpuProgram) {
		matrix[2][2] = c.z;
	}
	else {
		matrix[2][2] = -c.z;
	}
	matrix[2][3] = c.w;
}

void OgreRenderSystem::setAmbientLight(float r, float g, float b)
{
	state.ambient = packTruncated(r, g, b, 1.0f);
	sceneValid = false;
}

void OgreRenderSystem::_useLights(const Ogre::LightList& lights, unsigned short limit)
{
	Ogre::LightList::const_iterator i;
	Ogre::LightList::const_iterator iend = lights.end();
	unsigned short num = 0;
	for (i = lights.begin(); i != iend && num < limit; ++i, ++num) {
		setLight(num, *i);
	}
	for (; num < currentLights; ++num) {
		setLight(num, nullptr);
	}
	currentLights = std::min(limit, static_cast<unsigned short>(lights.size()));
}

void OgreRenderSystem::setShadingType(Ogre::ShadeOptions so)
{
	if (so == Ogre::SO_FLAT) {
		OGRE_EXCEPT(
			Ogre::Exception::ERR_NOT_IMPLEMENTED, "Flat shading is not supported", "OgreRenderSystem::setShadingType"
		);
	}
}

void OgreRenderSystem::setLightingEnabled(bool enabled)
{
	state.lighting = enabled;
}

void OgreRenderSystem::setLight(size_t index, Ogre::Light* light)
{
	if (index >= std::size(lights)) {
		if (light) {
			OGRE_EXCEPT(
				Ogre::Exception::ERR_RENDERINGAPI_ERROR, "Unable to enable light", "OgreRenderSystem::setLight"
			);
		}
		return;
	}

	Light& out = lights[index];

	if (!light) {
		out.enabled = false;
	}
	else {
		out = Light();
		switch (light->getType()) {
		case Ogre::Light::LT_POINT:
			out.type = D3DLIGHT_POINT;
			break;
		case Ogre::Light::LT_DIRECTIONAL:
			out.type = D3DLIGHT_DIRECTIONAL;
			break;
		case Ogre::Light::LT_SPOTLIGHT:
			out.type = D3DLIGHT_SPOT;
			out.falloff = light->getSpotlightFalloff();
			out.theta = light->getSpotlightInnerAngle().valueRadians();
			out.phi = light->getSpotlightOuterAngle().valueRadians();
			break;
		}

		out.diffuse = light->getDiffuseColour();
		out.specular = light->getSpecularColour();

		if (light->getType() != Ogre::Light::LT_DIRECTIONAL) {
			out.position = light->getDerivedPosition();
		}
		if (light->getType() != Ogre::Light::LT_POINT) {
			out.direction = light->getDerivedDirection();
		}

		out.range = light->getAttenuationRange();
		out.attenuation0 = light->getAttenuationConstant();
		out.attenuation1 = light->getAttenuationLinear();
		out.attenuation2 = light->getAttenuationQuadric();
		out.enabled = true;
	}

	sceneValid = false;
}

void OgreRenderSystem::_setViewMatrix(const Ogre::Matrix4& m)
{
	state.view = m;
	state.view[2][0] = -state.view[2][0];
	state.view[2][1] = -state.view[2][1];
	state.view[2][2] = -state.view[2][2];
	state.view[2][3] = -state.view[2][3];
	sceneValid = false;
}

void OgreRenderSystem::_setProjectionMatrix(const Ogre::Matrix4& m)
{
	state.projection = m;
	if (mActiveRenderTarget->requiresTextureFlipping()) {
		state.projection[1][0] = -state.projection[1][0];
		state.projection[1][1] = -state.projection[1][1];
		state.projection[1][2] = -state.projection[1][2];
		state.projection[1][3] = -state.projection[1][3];
	}
	sceneValid = false;
}

void OgreRenderSystem::_setWorldMatrix(const Ogre::Matrix4& m)
{
	state.world = m;
}

void OgreRenderSystem::_setSurfaceParams(
	const Ogre::ColourValue& ambient,
	const Ogre::ColourValue& diffuse,
	const Ogre::ColourValue& specular,
	const Ogre::ColourValue& emissive,
	Ogre::Real shininess,
	Ogre::TrackVertexColourType tracking
)
{
	state.materialDiffuse = diffuse;
	state.materialAmbient = ambient;
	state.materialSpecular = specular;
	state.materialEmissive = emissive;
	state.materialPower = shininess;

	if (tracking != Ogre::TVC_NONE) {
		state.colorVertex = true;
		state.ambientSource = (tracking & Ogre::TVC_AMBIENT) ? D3DMCS_COLOR1 : D3DMCS_MATERIAL;
		state.diffuseSource = (tracking & Ogre::TVC_DIFFUSE) ? D3DMCS_COLOR1 : D3DMCS_MATERIAL;
		state.specularSource = (tracking & Ogre::TVC_SPECULAR) ? D3DMCS_COLOR1 : D3DMCS_MATERIAL;
		state.emissiveSource = (tracking & Ogre::TVC_EMISSIVE) ? D3DMCS_COLOR1 : D3DMCS_MATERIAL;
	}
	else {
		state.colorVertex = false;
	}
}

void OgreRenderSystem::_setPointParameters(
	Ogre::Real size,
	bool attenuationEnabled,
	Ogre::Real constant,
	Ogre::Real linear,
	Ogre::Real quadratic,
	Ogre::Real minSize,
	Ogre::Real maxSize
)
{
	if (attenuationEnabled) {
		OGRE_EXCEPT(
			Ogre::Exception::ERR_NOT_IMPLEMENTED,
			"Point attenuation is not supported",
			"OgreRenderSystem::_setPointParameters"
		);
	}
	if (maxSize == 0.0f) {
		maxSize = mCapabilities->getMaxPointSize();
	}
	state.pointSize = std::clamp(size, minSize, maxSize);
}

void OgreRenderSystem::_setPointSpritesEnabled(bool enabled)
{
	if (enabled) {
		OGRE_EXCEPT(
			Ogre::Exception::ERR_NOT_IMPLEMENTED,
			"Point sprites are not supported",
			"OgreRenderSystem::_setPointSpritesEnabled"
		);
	}
}

void OgreRenderSystem::_setTexture(size_t unit, bool enabled, const Ogre::TexturePtr& texPtr)
{
	Stage& stage = stages[unit];
	if (enabled && !texPtr.isNull()) {
		texPtr->touch();
		OgreTexture* texture = static_cast<OgreTexture*>(texPtr.get());
		if (stage.texture != texture) {
			stage.texture = texture;
			stage.textureType = texture->getTextureType();
		}
	}
	else {
		stage.colorOp = D3DTOP_DISABLE;
		stage.texture = nullptr;
		stage.autoTexCoordType = Ogre::TEXCALC_NONE;
		stage.coordIndex = 0;
		stage.textureType = Ogre::TEX_TYPE_2D;
	}
}

void OgreRenderSystem::_setVertexTexture(size_t unit, const Ogre::TexturePtr& tex)
{
	if (!tex.isNull()) {
		OGRE_EXCEPT(
			Ogre::Exception::ERR_NOT_IMPLEMENTED,
			"Vertex texture fetch is not supported",
			"OgreRenderSystem::_setVertexTexture"
		);
	}
}

void OgreRenderSystem::_disableTextureUnit(size_t texUnit)
{
	RenderSystem::_disableTextureUnit(texUnit);
	static Ogre::TexturePtr nullPtr;
	_setVertexTexture(texUnit, nullPtr);
}

void OgreRenderSystem::_setTextureCoordSet(size_t unit, size_t index)
{
	if (index >= texCoordSetCount) {
		OGRE_EXCEPT(
			Ogre::Exception::ERR_NOT_IMPLEMENTED,
			"Texture coordinate set " + Ogre::StringConverter::toString(index) + " is not supported",
			"OgreRenderSystem::_setTextureCoordSet"
		);
	}

	Stage& stage = stages[unit];
	stage.coordIndex = static_cast<uint32_t>(index);
	stage.texCoordIndex = toTexCoordIndex(stage.autoTexCoordType) | stage.coordIndex;
}

void OgreRenderSystem::_setTextureCoordCalculation(
	size_t unit, Ogre::TexCoordCalcMethod m, const Ogre::Frustum* frustum
)
{
	Stage& stage = stages[unit];
	stage.autoTexCoordType = m;
	stage.frustum = frustum;
	stage.texCoordIndex = toTexCoordIndex(m) | stage.coordIndex;
}

void OgreRenderSystem::_setTextureMipmapBias(size_t unit, float bias)
{
	stages[unit].mipmapBias = bias;
}

void OgreRenderSystem::_setTextureMatrix(size_t unit, const Ogre::Matrix4& xform)
{
	Stage& stage = stages[unit];
	Ogre::Matrix4 newMat = xform;
	Ogre::TexCoordCalcMethod autoTexCoordType = stage.autoTexCoordType;

	if (autoTexCoordType == Ogre::TEXCALC_ENVIRONMENT_MAP) {
		Ogre::Matrix4 ogreMatEnvMap = Ogre::Matrix4::IDENTITY;
		ogreMatEnvMap[1][1] = -1.0f;
		newMat = newMat.concatenate(ogreMatEnvMap);
	}

	if (autoTexCoordType == Ogre::TEXCALC_ENVIRONMENT_MAP_REFLECTION) {
		Ogre::Matrix4 ogreViewTransposed;
		ogreViewTransposed[0][0] = state.view[0][0];
		ogreViewTransposed[0][1] = state.view[1][0];
		ogreViewTransposed[0][2] = state.view[2][0];
		ogreViewTransposed[0][3] = 0.0f;

		ogreViewTransposed[1][0] = state.view[0][1];
		ogreViewTransposed[1][1] = state.view[1][1];
		ogreViewTransposed[1][2] = state.view[2][1];
		ogreViewTransposed[1][3] = 0.0f;

		ogreViewTransposed[2][0] = state.view[0][2];
		ogreViewTransposed[2][1] = state.view[1][2];
		ogreViewTransposed[2][2] = state.view[2][2];
		ogreViewTransposed[2][3] = 0.0f;

		ogreViewTransposed[3][0] = 0.0f;
		ogreViewTransposed[3][1] = 0.0f;
		ogreViewTransposed[3][2] = 0.0f;
		ogreViewTransposed[3][3] = 1.0f;

		newMat = newMat.concatenate(ogreViewTransposed);
	}

	if (autoTexCoordType == Ogre::TEXCALC_PROJECTIVE_TEXTURE) {
		newMat = state.view.inverse();
		newMat = stage.frustum->getViewMatrix() * newMat;
		newMat = stage.frustum->getProjectionMatrix() * newMat;
		newMat = Ogre::Matrix4::CLIPSPACE2DTOIMAGESPACE * newMat;
		newMat = xform * newMat;
	}

	if (autoTexCoordType != Ogre::TEXCALC_NONE && autoTexCoordType != Ogre::TEXCALC_PROJECTIVE_TEXTURE) {
		newMat[2][0] = -newMat[2][0];
		newMat[2][1] = -newMat[2][1];
		newMat[2][2] = -newMat[2][2];
		newMat[2][3] = -newMat[2][3];
	}

	Ogre::Matrix4 d3dMat = newMat.transpose();

	if (d3dMat != Ogre::Matrix4::IDENTITY) {
		const bool normal = stage.textureType == Ogre::TEX_TYPE_1D || stage.textureType == Ogre::TEX_TYPE_2D;
		if (autoTexCoordType == Ogre::TEXCALC_NONE && normal) {
			std::swap(d3dMat[2][0], d3dMat[3][0]);
			std::swap(d3dMat[2][1], d3dMat[3][1]);
			std::swap(d3dMat[2][2], d3dMat[3][2]);
			std::swap(d3dMat[2][3], d3dMat[3][3]);
		}

		uint32_t texCoordDim = D3DTTFF_COUNT2;
		if (autoTexCoordType == Ogre::TEXCALC_PROJECTIVE_TEXTURE) {
			if (normal) {
				std::swap(d3dMat[0][2], d3dMat[0][3]);
				std::swap(d3dMat[1][2], d3dMat[1][3]);
				std::swap(d3dMat[2][2], d3dMat[2][3]);
				std::swap(d3dMat[3][2], d3dMat[3][3]);
				texCoordDim = D3DTTFF_PROJECTED | D3DTTFF_COUNT3;
			}
			else {
				texCoordDim = D3DTTFF_PROJECTED | D3DTTFF_COUNT4;
			}
		}
		else {
			texCoordDim = normal ? D3DTTFF_COUNT2 : D3DTTFF_COUNT3;
		}

		stage.transformFlags = texCoordDim;
		stage.transform = d3dMat;
	}
	else {
		stage.transformFlags = D3DTTFF_DISABLE;
	}
}

void OgreRenderSystem::_setTextureAddressingMode(size_t unit, const Ogre::TextureUnitState::UVWAddressingMode& uvw)
{
	stages[unit].addressU = toTextureAddress(uvw.u);
	stages[unit].addressV = toTextureAddress(uvw.v);
}

void OgreRenderSystem::_setTextureBorderColour(size_t unit, const Ogre::ColourValue& colour)
{
	stages[unit].borderColor = colour.getAsARGB();
}

void OgreRenderSystem::_setTextureBlendMode(size_t unit, const Ogre::LayerBlendModeEx& bm)
{
	Stage& stage = stages[unit];
	const bool colour = bm.blendType == Ogre::LBT_COLOUR;
	if (!colour && bm.blendType != Ogre::LBT_ALPHA) {
		OGRE_EXCEPT(Ogre::Exception::ERR_INVALIDPARAMS, "Invalid blend type", "OgreRenderSystem::_setTextureBlendMode");
	}

	if (bm.operation == Ogre::LBX_BLEND_MANUAL) {
		state.textureFactor = packRounded(0.0f, 0.0f, 0.0f, bm.factor);
	}
	(colour ? stage.colorOp : stage.alphaOp) = toTextureOp(bm.operation);

	uint32_t manual;
	if (colour) {
		manual = packRounded(bm.colourArg1.r, bm.colourArg1.g, bm.colourArg1.b, bm.colourArg1.a);
		mManualBlendColours[unit][0] = bm.colourArg1;
	}
	else {
		manual = packRounded(
			mManualBlendColours[unit][0].r, mManualBlendColours[unit][0].g, mManualBlendColours[unit][0].b, bm.alphaArg1
		);
	}
	if (bm.source1 == Ogre::LBS_MANUAL) {
		stage.constant = manual;
	}
	(colour ? stage.colorArg1 : stage.alphaArg1) = toTextureArgument(bm.source1);

	if (colour) {
		manual = packRounded(bm.colourArg2.r, bm.colourArg2.g, bm.colourArg2.b, bm.colourArg2.a);
		mManualBlendColours[unit][1] = bm.colourArg1;
	}
	else {
		manual = packRounded(
			mManualBlendColours[unit][1].r, mManualBlendColours[unit][1].g, mManualBlendColours[unit][1].b, bm.alphaArg2
		);
	}
	if (bm.source2 == Ogre::LBS_MANUAL) {
		stage.constant = manual;
	}
	(colour ? stage.colorArg2 : stage.alphaArg2) = toTextureArgument(bm.source2);

	if (bm.operation == Ogre::LBX_BLEND_DIFFUSE_COLOUR) {
		(colour ? stage.colorArg0 : stage.alphaArg0) = D3DTA_DIFFUSE;
	}
}

void OgreRenderSystem::_setSceneBlending(Ogre::SceneBlendFactor sourceFactor, Ogre::SceneBlendFactor destFactor)
{
	if (sourceFactor == Ogre::SBF_ONE && destFactor == Ogre::SBF_ZERO) {
		state.alphaBlend = false;
	}
	else {
		state.alphaBlend = true;
		state.sourceBlend = toBlendFactor(sourceFactor);
		state.destinationBlend = toBlendFactor(destFactor);
	}
}

void OgreRenderSystem::_setAlphaRejectSettings(Ogre::CompareFunction func, unsigned char value)
{
	state.alphaTest = func != Ogre::CMPF_ALWAYS_PASS;
	state.alphaFunc = toCompare(func);
	state.alphaRef = value;
}

void OgreRenderSystem::_setCullingMode(Ogre::CullingMode mode)
{
	const bool flip = (mActiveRenderTarget->requiresTextureFlipping() && !mInvertVertexWinding) ||
					  (!mActiveRenderTarget->requiresTextureFlipping() && mInvertVertexWinding);

	switch (mode) {
	case Ogre::CULL_NONE:
		state.cullMode = D3DCULL_NONE;
		break;
	case Ogre::CULL_CLOCKWISE:
		state.cullMode = flip ? D3DCULL_CCW : D3DCULL_CW;
		break;
	case Ogre::CULL_ANTICLOCKWISE:
		state.cullMode = flip ? D3DCULL_CW : D3DCULL_CCW;
		break;
	}
}

void OgreRenderSystem::_setDepthBufferParams(bool depthTest, bool depthWrite, Ogre::CompareFunction depthFunction)
{
	_setDepthBufferCheckEnabled(depthTest);
	_setDepthBufferWriteEnabled(depthWrite);
	_setDepthBufferFunction(depthFunction);
}

void OgreRenderSystem::_setDepthBufferCheckEnabled(bool enabled)
{
	state.zEnable = enabled;
}

void OgreRenderSystem::_setDepthBufferWriteEnabled(bool enabled)
{
	state.zWrite = enabled;
}

void OgreRenderSystem::_setDepthBufferFunction(Ogre::CompareFunction func)
{
	state.zFunc = toCompare(func);
}

void OgreRenderSystem::_setDepthBias(float constantBias, float slopeScaleBias)
{
	state.depthBias = -constantBias / 250000.0f;
	state.slopeScaleDepthBias = -slopeScaleBias;
}

void OgreRenderSystem::_setColourBufferWriteEnabled(bool red, bool green, bool blue, bool alpha)
{
	state.colorWrite = {red, green, blue, alpha};
}

void OgreRenderSystem::_setFog(
	Ogre::FogMode mode,
	const Ogre::ColourValue& colour,
	Ogre::Real expDensity,
	Ogre::Real linearStart,
	Ogre::Real linearEnd
)
{
	if (mode != Ogre::FOG_NONE) {
		OGRE_EXCEPT(Ogre::Exception::ERR_NOT_IMPLEMENTED, "Fog is not supported", "OgreRenderSystem::_setFog");
	}
}

void OgreRenderSystem::_setPolygonMode(Ogre::PolygonMode level)
{
	if (level != Ogre::PM_SOLID) {
		OGRE_EXCEPT(
			Ogre::Exception::ERR_NOT_IMPLEMENTED,
			"Only solid polygons are supported",
			"OgreRenderSystem::_setPolygonMode"
		);
	}
}

void OgreRenderSystem::setStencilCheckEnabled(bool enabled)
{
	state.stencilEnable = enabled;
}

void OgreRenderSystem::setStencilBufferParams(
	Ogre::CompareFunction func,
	Ogre::uint32 refValue,
	Ogre::uint32 mask,
	Ogre::StencilOperation stencilFailOp,
	Ogre::StencilOperation depthFailOp,
	Ogre::StencilOperation passOp,
	bool twoSidedOperation
)
{
	bool flip;

	if (twoSidedOperation) {
		if (!mCapabilities->hasCapability(Ogre::RSC_TWO_SIDED_STENCIL)) {
			OGRE_EXCEPT(
				Ogre::Exception::ERR_INVALIDPARAMS,
				"2-sided stencils are not supported",
				"OgreRenderSystem::setStencilBufferParams"
			);
		}
		state.twoSidedStencil = true;
		flip = (mInvertVertexWinding && mActiveRenderTarget->requiresTextureFlipping()) ||
			   (!mInvertVertexWinding && !mActiveRenderTarget->requiresTextureFlipping());

		state.ccwStencilFail = toStencilOperation(stencilFailOp, !flip);
		state.ccwStencilZFail = toStencilOperation(depthFailOp, !flip);
		state.ccwStencilPass = toStencilOperation(passOp, !flip);
	}
	else {
		state.twoSidedStencil = false;
		flip = false;
	}

	if (mask != 0xFFFFFFFF) {
		OGRE_EXCEPT(
			Ogre::Exception::ERR_NOT_IMPLEMENTED,
			"Stencil masks are not supported",
			"OgreRenderSystem::setStencilBufferParams"
		);
	}

	state.stencilFunc = toCompare(func);
	state.stencilRef = refValue;
	state.stencilFail = toStencilOperation(stencilFailOp, flip);
	state.stencilZFail = toStencilOperation(depthFailOp, flip);
	state.stencilPass = toStencilOperation(passOp, flip);
}

void OgreRenderSystem::_setTextureUnitFiltering(size_t unit, Ogre::FilterType ftype, Ogre::FilterOptions filter)
{
	Stage& stage = stages[unit];
	switch (ftype) {
	case Ogre::FT_MIN:
		stage.minFilter = toTextureFilter(ftype, filter);
		break;
	case Ogre::FT_MAG:
		stage.magFilter = toTextureFilter(ftype, filter);
		break;
	case Ogre::FT_MIP:
		stage.mipFilter = toTextureFilter(ftype, filter);
		break;
	}
}

void OgreRenderSystem::_setTextureLayerAnisotropy(size_t unit, unsigned int maxAnisotropy)
{
	stages[unit].maxAnisotropy = std::min(maxAnisotropy, anisotropyLimit);
}

void OgreRenderSystem::setVertexDeclaration(Ogre::VertexDeclaration* decl)
{
	vertexDeclaration = decl;
}

void OgreRenderSystem::setVertexBufferBinding(Ogre::VertexBufferBinding* binding)
{
	vertexBufferBinding = binding;
}

void OgreRenderSystem::setNormaliseNormals(bool normalise)
{
	state.normalizeNormals = normalise;
}

void OgreRenderSystem::_setViewport(Ogre::Viewport* vp)
{
	if (vp != mActiveViewport || vp->_isUpdated()) {
		mActiveViewport = vp;
		mActiveRenderTarget = vp->getTarget();

		OgreRenderWindow* window = static_cast<OgreRenderWindow*>(mActiveRenderTarget);
		if (window->getTarget() != target) {
			flush();
			target = window->getTarget();
		}
		targetWidth = window->getWidth();
		targetHeight = window->getHeight();
		targetSamples = window->getSamples();

		if (vp->getActualLeft() != 0 || vp->getActualTop() != 0 ||
			vp->getActualWidth() != static_cast<int>(targetWidth) ||
			vp->getActualHeight() != static_cast<int>(targetHeight)) {
			OGRE_EXCEPT(
				Ogre::Exception::ERR_NOT_IMPLEMENTED,
				"Only full-window viewports are supported",
				"OgreRenderSystem::_setViewport"
			);
		}

		_setCullingMode(mCullingMode);
		sceneValid = false;
		programValid = false;

		vp->_clearUpdatedFlag();
	}
}

void OgreRenderSystem::_beginFrame()
{
	if (!mActiveViewport) {
		OGRE_EXCEPT(
			Ogre::Exception::ERR_INTERNAL_ERROR,
			"Cannot begin frame - no viewport selected.",
			"OgreRenderSystem::_beginFrame"
		);
	}

	if (!basicStatesInitialised) {
		state.specularEnable = true;
		basicStatesInitialised = true;
	}
}

void OgreRenderSystem::_endFrame()
{
}

void OgreRenderSystem::beginRecording()
{
	if (!frameOpen) {
		device.beginFrame();
		frameOpen = true;
		frameSerial++;
		sceneValid = false;
		programValid = false;
	}
	if (pass.target != target) {
		flush();
		pass = Gpu::Pass();
		pass.target = target;
		pass.clearColor = false;
		pass.clearDepth = false;
		pass.clearStencil = false;
	}
}

void OgreRenderSystem::flush()
{
	if (pass.target && (!draws.empty() || pass.clearColor || pass.clearDepth || pass.clearStencil)) {
		pass.draws = draws;
		device.render(pass);
	}
	draws.clear();
	pass.clearColor = false;
	pass.clearDepth = false;
	pass.clearStencil = false;

	for (Gpu::Buffer buffer : retiredBuffers) {
		device.destroy(buffer);
	}
	retiredBuffers.clear();
	for (Gpu::Texture texture : retiredTextures) {
		device.destroy(texture);
	}
	retiredTextures.clear();
}

void OgreRenderSystem::_destroy(Gpu::Buffer buffer)
{
	if (draws.empty()) {
		device.destroy(buffer);
	}
	else {
		retiredBuffers.push_back(buffer);
	}
}

void OgreRenderSystem::_destroy(Gpu::Texture texture)
{
	if (draws.empty()) {
		device.destroy(texture);
	}
	else {
		retiredTextures.push_back(texture);
	}
}

void OgreRenderSystem::clearFrameBuffer(
	unsigned int buffers, const Ogre::ColourValue& colour, Ogre::Real depth, unsigned short stencil
)
{
	if (state.scissorTest) {
		OGRE_EXCEPT(
			Ogre::Exception::ERR_NOT_IMPLEMENTED,
			"Scissored clears are not supported",
			"OgreRenderSystem::clearFrameBuffer"
		);
	}

	beginRecording();
	if (!draws.empty()) {
		flush();
	}

	if (buffers & Ogre::FBT_COLOUR) {
		pass.clearColor = true;
		unpack(colour.getAsARGB(), pass.color);
	}
	if (buffers & Ogre::FBT_DEPTH) {
		pass.clearDepth = true;
		pass.depth = depth;
	}
	if ((buffers & Ogre::FBT_STENCIL) && mCapabilities->hasCapability(Ogre::RSC_HWSTENCIL)) {
		pass.clearStencil = true;
		pass.stencil = stencil;
	}
}

void OgreRenderSystem::_present(Gpu::Swapchain swapchain, Gpu::Target source)
{
	flush();
	if (frameOpen) {
		device.endFrame();
		frameOpen = false;
	}
	device.present(swapchain, source);
}

void OgreRenderSystem::_releaseTarget(Gpu::Target released)
{
	if (released == target) {
		flush();
		if (frameOpen) {
			device.endFrame();
			frameOpen = false;
		}
		pass = Gpu::Pass();
		target = {};
	}
	device.destroy(released);
}

void OgreRenderSystem::_readTarget(Gpu::Target source, std::span<std::byte> pixels)
{
	flush();
	if (frameOpen) {
		device.endFrame();
		frameOpen = false;
	}
	device.read(source, pixels);
}

int OgreRenderSystem::getDepthBits() const
{
	return static_cast<int>(device.depthBits());
}

Gpu::PipelineDesc OgreRenderSystem::currentPipelineDesc() const
{
	Gpu::PipelineDesc pipelineDesc;
	pipelineDesc.samples = targetSamples;

	switch (state.cullMode) {
	case D3DCULL_CW:
		pipelineDesc.cull = Gpu::Cull::Back;
		break;
	case D3DCULL_CCW:
		pipelineDesc.cull = Gpu::Cull::Front;
		break;
	default:
		pipelineDesc.cull = Gpu::Cull::None;
		break;
	}

	if (state.alphaBlend) {
		pipelineDesc.blend = {true, state.sourceBlend, state.destinationBlend};
	}

	if (state.zEnable) {
		pipelineDesc.depth.compare = state.zFunc;
		pipelineDesc.depth.write = state.zWrite;
	}
	else {
		pipelineDesc.depth.compare = Gpu::Compare::Always;
		pipelineDesc.depth.write = false;
	}
	pipelineDesc.depth.bias = state.depthBias * depthBiasScale;
	pipelineDesc.depth.slopeBias = state.slopeScaleDepthBias;

	if (state.stencilEnable) {
		pipelineDesc.stencil.enabled = true;
		pipelineDesc.stencil.compare = state.stencilFunc;
		const Gpu::StencilFace clockwise = {state.stencilFail, state.stencilZFail, state.stencilPass};
		pipelineDesc.stencil.back = clockwise;
		pipelineDesc.stencil.front =
			state.twoSidedStencil ? Gpu::StencilFace{state.ccwStencilFail, state.ccwStencilZFail, state.ccwStencilPass}
								  : clockwise;
	}

	pipelineDesc.colorMask = state.colorWrite;
	return pipelineDesc;
}

Gpu::Pipeline OgreRenderSystem::pipeline(const Gpu::PipelineDesc& pipelineDesc)
{
	if (!lastPipeline || pipelineDesc != lastPipelineDesc) {
		lastPipelineDesc = pipelineDesc;
		lastPipeline = device.pipeline(pipelineDesc);
	}

	return lastPipeline;
}

Gpu::UniformBinding OgreRenderSystem::sceneBlock()
{
	if (sceneValid) {
		return lastScene;
	}

	SceneBlock block = {};
	Ogre::Matrix3 rotation;
	state.view.extract3x3Matrix(rotation);

	store(state.projection, block.projection);
	unpack(state.ambient, block.ambient);
	block.pixelOffset[0] = targetWidth ? 1.0f / targetWidth : 0.0f;
	block.pixelOffset[1] = targetHeight ? -1.0f / targetHeight : 0.0f;

	for (const Light& light : lights) {
		if (!light.enabled) {
			continue;
		}

		LightBlock& out = block.lights[block.lightCount++];
		const Ogre::Vector3 position = state.view * light.position;
		const Ogre::Vector3 direction = rotation * light.direction;

		out.position[0] = position.x;
		out.position[1] = position.y;
		out.position[2] = position.z;
		out.range = light.range;
		out.direction[0] = direction.x;
		out.direction[1] = direction.y;
		out.direction[2] = direction.z;
		out.type = light.type;
		store(light.diffuse, out.diffuse);
		store(light.specular, out.specular);
		out.attenuation[0] = light.attenuation0;
		out.attenuation[1] = light.attenuation1;
		out.attenuation[2] = light.attenuation2;
		out.falloff = light.falloff;
		out.spot[0] = std::cos(light.theta * 0.5f);
		out.spot[1] = std::cos(light.phi * 0.5f);
	}

	Gpu::Transient transient = device.allocate(Gpu::BufferUsage::Uniform, sizeof(block));
	std::memcpy(transient.data, &block, sizeof(block));

	lastScene = {transient.buffer, transient.offset};
	sceneValid = true;
	return lastScene;
}

Gpu::UniformBinding OgreRenderSystem::programBlock()
{
	if (programValid) {
		return lastProgram;
	}

	ProgramBlock block = {};
	static_assert(sizeof(block.constant) == sizeof(state.programConstants));
	std::memcpy(block.constant, state.programConstants, sizeof(block.constant));
	block.pixelOffset[0] = targetWidth ? 1.0f / targetWidth : 0.0f;
	block.pixelOffset[1] = targetHeight ? -1.0f / targetHeight : 0.0f;

	Gpu::Transient transient = device.allocate(Gpu::BufferUsage::Uniform, sizeof(block));
	std::memcpy(transient.data, &block, sizeof(block));

	lastProgram = {transient.buffer, transient.offset};
	programValid = true;
	return lastProgram;
}

Gpu::UniformBinding OgreRenderSystem::objectBlock(uint32_t present, const uint32_t texCoordComponents[texCoordSetCount])
{
	ObjectBlock block = {};
	store(state.view * state.world, block.worldView);
	store(state.materialDiffuse, block.diffuse);
	store(state.materialAmbient, block.ambient);
	store(state.materialSpecular, block.specular);
	store(state.materialEmissive, block.emissive);
	block.power = state.materialPower;
	block.pointSize = state.pointSize;

	if (state.lighting) {
		block.flags |= lightingFlag;
		if (state.colorVertex) {
			block.flags |= colorVertexFlag;
		}
	}
	if (state.normalizeNormals) {
		block.flags |= normalizeFlag;
	}
	if (state.specularEnable) {
		block.flags |= specularFlag;
	}
	if (present & (1u << diffuseLocation)) {
		block.flags |= diffuseFlag;
	}
	if (present & (1u << specularLocation)) {
		block.flags |= specularColorFlag;
	}
	block.sources = state.ambientSource | state.diffuseSource << sourceShift | state.specularSource << sourceShift * 2 |
					state.emissiveSource << sourceShift * 3;

	for (size_t unit = 0; unit < Gpu::maxTextures; unit++) {
		const Stage& stage = stages[unit];
		if (stage.colorOp == D3DTOP_DISABLE) {
			block.colorStage[unit][0] = D3DTOP_DISABLE;
			break;
		}

		block.colorStage[unit][0] = stage.colorOp;
		block.colorStage[unit][1] = stage.colorArg1;
		block.colorStage[unit][2] = stage.colorArg2;
		block.colorStage[unit][3] = stage.colorArg0;
		block.alphaStage[unit][0] = stage.alphaOp;
		block.alphaStage[unit][1] = stage.alphaArg1;
		block.alphaStage[unit][2] = stage.alphaArg2;
		block.alphaStage[unit][3] = stage.alphaArg0;
		block.coordStage[unit][0] = stage.texCoordIndex;
		block.coordStage[unit][1] = stage.transformFlags;
		block.coordStage[unit][2] = stage.texture ? 1 : 0;
		block.coordStage[unit][3] = texCoordComponents[stage.coordIndex];
		unpack(stage.constant, block.constant[unit]);
		store(stage.transform, block.textureMatrix[unit]);
	}

	unpack(state.textureFactor, block.textureFactor);
	block.alphaFunction = static_cast<uint32_t>(state.alphaTest ? state.alphaFunc : Gpu::Compare::Always);
	block.alphaReference = state.alphaRef;

	Gpu::Transient transient = device.allocate(Gpu::BufferUsage::Uniform, sizeof(block));
	std::memcpy(transient.data, &block, sizeof(block));

	return {transient.buffer, transient.offset};
}

Gpu::TextureBinding OgreRenderSystem::textureBinding(size_t unit)
{
	const Stage& stage = stages[unit];

	if (!stage.texture) {
		return {};
	}

	Gpu::SamplerDesc sampler;
	sampler.minify = stage.minFilter == D3DTEXF_POINT ? Gpu::Filter::Nearest : Gpu::Filter::Linear;
	sampler.magnify = stage.magFilter == D3DTEXF_POINT ? Gpu::Filter::Nearest : Gpu::Filter::Linear;
	sampler.mip = stage.mipFilter == D3DTEXF_LINEAR  ? Gpu::MipFilter::Linear
				  : stage.mipFilter == D3DTEXF_POINT ? Gpu::MipFilter::Nearest
													 : Gpu::MipFilter::None;
	sampler.addressU = toAddress(stage.addressU);
	sampler.addressV = toAddress(stage.addressV);
	if (stage.addressU == D3DTADDRESS_BORDER || stage.addressV == D3DTADDRESS_BORDER) {
		sampler.border = toBorder(stage.borderColor);
	}
	sampler.anisotropy = stage.minFilter == D3DTEXF_ANISOTROPIC ? static_cast<float>(stage.maxAnisotropy) : 1.0f;
	sampler.lodBias = stage.mipmapBias;

	return {stage.texture->getGpuTexture(), sampler};
}

void OgreRenderSystem::_render(const Ogre::RenderOperation& op)
{
	if (op.vertexData->vertexCount == 0) {
		return;
	}

	RenderSystem::_render(op);

	setVertexDeclaration(op.vertexData->vertexDeclaration);
	setVertexBufferBinding(op.vertexData->vertexBufferBinding);

	const size_t elements = op.useIndexes ? op.indexData->indexCount : op.vertexData->vertexCount;
	Gpu::Topology primType = Gpu::Topology::TriangleList;
	size_t primCount = 0;
	size_t count = 0;
	switch (op.operationType) {
	case Ogre::RenderOperation::OT_POINT_LIST:
		primType = Gpu::Topology::PointList;
		primCount = elements;
		count = primCount;
		break;
	case Ogre::RenderOperation::OT_LINE_LIST:
		primType = Gpu::Topology::LineList;
		primCount = elements / 2;
		count = primCount * 2;
		break;
	case Ogre::RenderOperation::OT_LINE_STRIP:
		primType = Gpu::Topology::LineStrip;
		primCount = elements - 1;
		count = elements;
		break;
	case Ogre::RenderOperation::OT_TRIANGLE_LIST:
		primType = Gpu::Topology::TriangleList;
		primCount = elements / 3;
		count = primCount * 3;
		break;
	case Ogre::RenderOperation::OT_TRIANGLE_STRIP:
		primType = Gpu::Topology::TriangleStrip;
		primCount = elements - 2;
		count = elements;
		break;
	case Ogre::RenderOperation::OT_TRIANGLE_FAN:
		primType = Gpu::Topology::TriangleList;
		primCount = elements - 2;
		count = primCount * 3;
		break;
	}

	if (!primCount || primCount > elements) {
		return;
	}

	do {
		drawPrimitive(op, primType, primCount, static_cast<uint32_t>(count));
	} while (updatePassIterationRenderState());
}

void OgreRenderSystem::drawPrimitive(
	const Ogre::RenderOperation& op, Gpu::Topology primType, size_t primCount, uint32_t count
)
{
	beginRecording();

	Gpu::Draw draw;
	Gpu::PipelineDesc pipelineDesc = currentPipelineDesc();
	pipelineDesc.vertex = state.vertexShader ? state.vertexShader : fixedFunctionVertex;
	pipelineDesc.fragment = fixedFunctionFragment;
	pipelineDesc.topology = primType;
	draw.count = count;
	const bool fan = op.operationType == Ogre::RenderOperation::OT_TRIANGLE_FAN;

	uint32_t present = 0;
	uint32_t texCoordComponents[texCoordSetCount] = {2, 2};
	uint16_t sources[Gpu::maxStreams];
	uint32_t streamCount = 0;
	Gpu::VertexLayout& layout = pipelineDesc.layout;

	for (const Ogre::VertexElement& element : vertexDeclaration->getElements()) {
		const int slot = toLocation(element);
		if (slot < 0 || (present & (1u << slot))) {
			continue;
		}

		uint32_t stream = 0;
		while (stream < streamCount && sources[stream] != element.getSource()) {
			stream++;
		}
		if (stream == streamCount) {
			if (streamCount == Gpu::maxStreams - 1) {
				OGRE_EXCEPT(
					Ogre::Exception::ERR_RENDERINGAPI_ERROR, "Too many vertex streams", "OgreRenderSystem::_render"
				);
			}
			sources[streamCount++] = element.getSource();
		}

		layout.attributes[layout.attributeCount++] = {
			static_cast<uint8_t>(slot),
			static_cast<uint8_t>(stream),
			toFormat(element.getType()),
			static_cast<uint16_t>(element.getOffset()),
		};
		present |= 1u << slot;
		if (slot >= texCoordLocation) {
			texCoordComponents[slot - texCoordLocation] = componentCount(element.getType());
		}
	}

	const size_t vertexStart = op.vertexData->vertexStart;
	for (uint32_t stream = 0; stream < streamCount; stream++) {
		OgreHardwareVertexBuffer* buffer =
			static_cast<OgreHardwareVertexBuffer*>(vertexBufferBinding->getBuffer(sources[stream]).get());
		uint32_t offset = 0;
		layout.streams[stream] = {static_cast<uint16_t>(buffer->getVertexSize()), false};
		draw.vertexBuffers[stream] = buffer->bind(offset);
		draw.vertexOffsets[stream] = offset + static_cast<uint32_t>(vertexStart * buffer->getVertexSize());
	}

	if (present != (1u << locationCount) - 1) {
		const uint32_t stream = streamCount++;
		layout.streams[stream] = {static_cast<uint16_t>(sizeof(Defaults)), true};
		draw.vertexBuffers[stream] = defaults;
		for (uint8_t slot = 0; slot < locationCount; slot++) {
			if (present & (1u << slot)) {
				continue;
			}
			Gpu::AttributeFormat format = Gpu::AttributeFormat::Float3;
			uint16_t offset = offsetof(Defaults, zero);
			if (slot == diffuseLocation) {
				format = Gpu::AttributeFormat::Unorm8x4;
				offset = offsetof(Defaults, diffuse);
			}
			else if (slot == specularLocation) {
				format = Gpu::AttributeFormat::Unorm8x4;
				offset = offsetof(Defaults, specular);
			}
			else if (slot >= texCoordLocation) {
				format = Gpu::AttributeFormat::Float2;
			}
			layout.attributes[layout.attributeCount++] = {slot, static_cast<uint8_t>(stream), format, offset};
		}
	}
	layout.streamCount = streamCount;

	if (fan) {
		Gpu::Transient indices = device.allocate(Gpu::BufferUsage::Index, draw.count * sizeof(uint32_t));
		uint32_t* out = reinterpret_cast<uint32_t*>(indices.data);
		if (op.useIndexes) {
			OgreHardwareIndexBuffer* buffer = static_cast<OgreHardwareIndexBuffer*>(op.indexData->indexBuffer.get());
			const std::byte* data = buffer->getData() + op.indexData->indexStart * buffer->getIndexSize();
			const bool wide = buffer->getType() == Ogre::HardwareIndexBuffer::IT_32BIT;
			const auto index = [&](size_t i) {
				if (wide) {
					uint32_t value;
					std::memcpy(&value, data + i * 4, 4);
					return value;
				}
				uint16_t value;
				std::memcpy(&value, data + i * 2, 2);
				return uint32_t(value);
			};
			for (size_t i = 0; i < primCount; i++) {
				out[i * 3] = index(i + 1);
				out[i * 3 + 1] = index(i + 2);
				out[i * 3 + 2] = index(0);
			}
		}
		else {
			for (size_t i = 0; i < primCount; i++) {
				out[i * 3] = static_cast<uint32_t>(i + 1);
				out[i * 3 + 1] = static_cast<uint32_t>(i + 2);
				out[i * 3 + 2] = 0;
			}
		}
		draw.indexBuffer = indices.buffer;
		draw.indexOffset = indices.offset;
		draw.indexFormat = Gpu::IndexFormat::Uint32;
	}
	else if (op.useIndexes) {
		OgreHardwareIndexBuffer* buffer = static_cast<OgreHardwareIndexBuffer*>(op.indexData->indexBuffer.get());
		uint32_t offset = 0;
		draw.indexBuffer = buffer->bind(offset);
		draw.indexOffset = offset + static_cast<uint32_t>(op.indexData->indexStart * buffer->getIndexSize());
		draw.indexFormat = buffer->getType() == Ogre::HardwareIndexBuffer::IT_32BIT ? Gpu::IndexFormat::Uint32
																					: Gpu::IndexFormat::Uint16;
	}

	if (state.stencilEnable) {
		draw.stencilReference = state.stencilRef;
	}

	if (state.scissorTest) {
		draw.scissor = state.scissor;
		if (draw.scissor.width == 0 || draw.scissor.height == 0) {
			return;
		}
	}

	draw.pipeline = pipeline(pipelineDesc);
	for (size_t unit = 0; unit < Gpu::maxTextures && stages[unit].colorOp != D3DTOP_DISABLE; unit++) {
		draw.textures[unit] = textureBinding(unit);
	}
	draw.sharedBlock = state.vertexShader ? programBlock() : sceneBlock();
	draw.drawBlock = objectBlock(present, texCoordComponents);

	draws.push_back(draw);
}

void OgreRenderSystem::bindGpuProgram(Ogre::GpuProgram* prg)
{
	state.vertexShader = static_cast<OgreGpuProgram*>(prg)->getVertexShader();
	RenderSystem::bindGpuProgram(prg);
}

void OgreRenderSystem::unbindGpuProgram(Ogre::GpuProgramType gptype)
{
	mActiveVertexGpuProgramParameters.setNull();
	state.vertexShader = {};
	RenderSystem::unbindGpuProgram(gptype);
}

void OgreRenderSystem::bindGpuProgramParameters(Ogre::GpuProgramType gptype, Ogre::GpuProgramParametersSharedPtr params)
{
	const Ogre::GpuLogicalBufferStruct* floatLogical = params->getFloatLogicalBufferStruct();
	const Ogre::GpuLogicalBufferStruct* intLogical = params->getIntLogicalBufferStruct();

	mActiveVertexGpuProgramParameters = params;
	{
		OGRE_LOCK_MUTEX(floatLogical->mutex)

		for (const auto& [logicalIndex, use] : floatLogical->map) {
			const size_t slotCount = use.currentSize / 4;
			if (logicalIndex + slotCount > std::size(state.programConstants)) {
				OGRE_EXCEPT(
					Ogre::Exception::ERR_RENDERINGAPI_ERROR,
					"Unable to upload vertex shader float parameters",
					"OgreRenderSystem::bindGpuProgramParameters"
				);
			}
			std::memcpy(
				state.programConstants[logicalIndex],
				params->getFloatPointer(use.physicalIndex),
				slotCount * 4 * sizeof(float)
			);
		}
	}
	{
		OGRE_LOCK_MUTEX(intLogical->mutex)

		if (!intLogical->map.empty()) {
			OGRE_EXCEPT(
				Ogre::Exception::ERR_RENDERINGAPI_ERROR,
				"Unable to upload vertex shader int parameters",
				"OgreRenderSystem::bindGpuProgramParameters"
			);
		}
	}
	programValid = false;
}

void OgreRenderSystem::bindGpuProgramPassIterationParameters(Ogre::GpuProgramType gptype)
{
	if (gptype != Ogre::GPT_VERTEX_PROGRAM || !mActiveVertexGpuProgramParameters->hasPassIterationNumber()) {
		return;
	}

	const size_t physicalIndex = mActiveVertexGpuProgramParameters->getPassIterationNumberIndex();
	const size_t logicalIndex = mActiveVertexGpuProgramParameters->getFloatLogicalIndexForPhysicalIndex(physicalIndex);
	if (logicalIndex >= std::size(state.programConstants)) {
		OGRE_EXCEPT(
			Ogre::Exception::ERR_RENDERINGAPI_ERROR,
			"Unable to upload vertex shader multi pass parameters",
			"OgreRenderSystem::bindGpuProgramPassIterationParameters"
		);
	}
	std::memcpy(
		state.programConstants[logicalIndex],
		mActiveVertexGpuProgramParameters->getFloatPointer(physicalIndex),
		4 * sizeof(float)
	);
	programValid = false;
}

void OgreRenderSystem::setClipPlanes(const Ogre::PlaneList& clipPlanes)
{
	if (!clipPlanes.empty()) {
		OGRE_EXCEPT(
			Ogre::Exception::ERR_NOT_IMPLEMENTED,
			"User clip planes are not supported",
			"OgreRenderSystem::setClipPlanes"
		);
	}
}

void OgreRenderSystem::setClipPlane(Ogre::ushort index, Ogre::Real A, Ogre::Real B, Ogre::Real C, Ogre::Real D)
{
	OGRE_EXCEPT(
		Ogre::Exception::ERR_NOT_IMPLEMENTED, "User clip planes are not supported", "OgreRenderSystem::setClipPlane"
	);
}

void OgreRenderSystem::enableClipPlane(Ogre::ushort index, bool enable)
{
	if (enable) {
		OGRE_EXCEPT(
			Ogre::Exception::ERR_NOT_IMPLEMENTED,
			"User clip planes are not supported",
			"OgreRenderSystem::enableClipPlane"
		);
	}
}

void OgreRenderSystem::setScissorTest(bool enabled, size_t left, size_t top, size_t right, size_t bottom)
{
	state.scissorTest = enabled;
	if (enabled) {
		state.scissor = {
			static_cast<int32_t>(left),
			static_cast<int32_t>(top),
			static_cast<uint32_t>(right > left ? right - left : 0),
			static_cast<uint32_t>(bottom > top ? bottom - top : 0),
		};
	}
}

Ogre::Real OgreRenderSystem::getHorizontalTexelOffset()
{
	return -0.5f;
}

Ogre::Real OgreRenderSystem::getVerticalTexelOffset()
{
	return -0.5f;
}

Ogre::Real OgreRenderSystem::getMinimumDepthInputValue()
{
	return 0.0f;
}

Ogre::Real OgreRenderSystem::getMaximumDepthInputValue()
{
	return -1.0f;
}

void OgreRenderSystem::registerThread()
{
}

void OgreRenderSystem::unregisterThread()
{
}

void OgreRenderSystem::preExtraThreadsStarted()
{
}

void OgreRenderSystem::postExtraThreadsStarted()
{
}

} // namespace RBX::Render
