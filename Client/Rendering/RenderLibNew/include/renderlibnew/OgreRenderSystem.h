#ifndef RENDERLIBNEW_OGRERENDERSYSTEM_H
#define RENDERLIBNEW_OGRERENDERSYSTEM_H

#include "gpu/Device.h"

#include <OgreMatrix4.h>
#include <OgreRenderSystem.h>
#include <OgreVector3.h>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace RBX::Render {

class OgreGpuProgramManager;
class OgreHardwareBufferManager;
class OgreRenderWindow;
class OgreTexture;

class OgreRenderSystem : public Ogre::RenderSystem
{
public:
	static constexpr size_t MAX_LIGHTS = 8;
	static constexpr size_t programConstantCount = 63;
	static constexpr size_t texCoordSetCount = 2;

	explicit OgreRenderSystem(Gpu::Device& device);
	~OgreRenderSystem() override;

	Gpu::Device& getDevice() const { return device; }

	const Ogre::String& getName() const override;
	Ogre::ConfigOptionMap& getConfigOptions() override;
	void setConfigOption(const Ogre::String& name, const Ogre::String& value) override;
	Ogre::String validateConfigOptions() override;
	Ogre::RenderWindow* initialise(
		bool autoCreateWindow, const Ogre::String& windowTitle = "OGRE Render Window"
	) override;
	void reinitialise() override;
	void shutdown() override;

	Ogre::RenderWindow* createRenderWindow(
		const Ogre::String& name,
		unsigned int width,
		unsigned int height,
		bool fullScreen,
		const Ogre::NameValuePairList* miscParams = 0
	) override;
	Ogre::MultiRenderTarget* createMultiRenderTarget(const Ogre::String& name) override;
	Ogre::HardwareOcclusionQuery* createHardwareOcclusionQuery() override;

	Ogre::String getErrorDescription(long errorNumber) const override;
	Ogre::VertexElementType getColourVertexElementType() const override;

	void setAmbientLight(float r, float g, float b) override;
	void setShadingType(Ogre::ShadeOptions so) override;
	void setLightingEnabled(bool enabled) override;
	void setStencilCheckEnabled(bool enabled) override;
	void setStencilBufferParams(
		Ogre::CompareFunction func = Ogre::CMPF_ALWAYS_PASS,
		Ogre::uint32 refValue = 0,
		Ogre::uint32 mask = 0xFFFFFFFF,
		Ogre::StencilOperation stencilFailOp = Ogre::SOP_KEEP,
		Ogre::StencilOperation depthFailOp = Ogre::SOP_KEEP,
		Ogre::StencilOperation passOp = Ogre::SOP_KEEP,
		bool twoSidedOperation = false
	) override;
	void setNormaliseNormals(bool normalise) override;

	void _useLights(const Ogre::LightList& lights, unsigned short limit) override;
	void _setWorldMatrix(const Ogre::Matrix4& m) override;
	void _setViewMatrix(const Ogre::Matrix4& m) override;
	void _setProjectionMatrix(const Ogre::Matrix4& m) override;
	void _setSurfaceParams(
		const Ogre::ColourValue& ambient,
		const Ogre::ColourValue& diffuse,
		const Ogre::ColourValue& specular,
		const Ogre::ColourValue& emissive,
		Ogre::Real shininess,
		Ogre::TrackVertexColourType tracking
	) override;
	void _setPointSpritesEnabled(bool enabled) override;
	void _setPointParameters(
		Ogre::Real size,
		bool attenuationEnabled,
		Ogre::Real constant,
		Ogre::Real linear,
		Ogre::Real quadratic,
		Ogre::Real minSize,
		Ogre::Real maxSize
	) override;
	void _setTexture(size_t unit, bool enabled, const Ogre::TexturePtr& texPtr) override;
	void _setVertexTexture(size_t unit, const Ogre::TexturePtr& tex) override;
	void _disableTextureUnit(size_t texUnit) override;
	void _setTextureCoordSet(size_t unit, size_t index) override;
	void _setTextureCoordCalculation(
		size_t unit, Ogre::TexCoordCalcMethod m, const Ogre::Frustum* frustum = 0
	) override;
	void _setTextureBlendMode(size_t unit, const Ogre::LayerBlendModeEx& bm) override;
	void _setTextureAddressingMode(size_t unit, const Ogre::TextureUnitState::UVWAddressingMode& uvw) override;
	void _setTextureBorderColour(size_t unit, const Ogre::ColourValue& colour) override;
	void _setTextureMipmapBias(size_t unit, float bias) override;
	void _setTextureMatrix(size_t unit, const Ogre::Matrix4& xform) override;
	void _setSceneBlending(Ogre::SceneBlendFactor sourceFactor, Ogre::SceneBlendFactor destFactor) override;
	void _setAlphaRejectSettings(Ogre::CompareFunction func, unsigned char value) override;
	void _setViewport(Ogre::Viewport* vp) override;
	void _beginFrame() override;
	void _endFrame() override;
	void _setCullingMode(Ogre::CullingMode mode) override;
	void _setDepthBufferParams(
		bool depthTest = true, bool depthWrite = true, Ogre::CompareFunction depthFunction = Ogre::CMPF_LESS_EQUAL
	) override;
	void _setDepthBufferCheckEnabled(bool enabled = true) override;
	void _setColourBufferWriteEnabled(bool red, bool green, bool blue, bool alpha) override;
	void _setDepthBufferWriteEnabled(bool enabled = true) override;
	void _setDepthBufferFunction(Ogre::CompareFunction func = Ogre::CMPF_LESS_EQUAL) override;
	void _setDepthBias(float constantBias, float slopeScaleBias) override;
	void _setFog(
		Ogre::FogMode mode = Ogre::FOG_NONE,
		const Ogre::ColourValue& colour = Ogre::ColourValue::White,
		Ogre::Real expDensity = 1.0,
		Ogre::Real linearStart = 0.0,
		Ogre::Real linearEnd = 1.0
	) override;
	void _convertProjectionMatrix(
		const Ogre::Matrix4& matrix, Ogre::Matrix4& dest, bool forGpuProgram = false
	) override;
	void _makeProjectionMatrix(
		const Ogre::Radian& fovy,
		Ogre::Real aspect,
		Ogre::Real nearPlane,
		Ogre::Real farPlane,
		Ogre::Matrix4& dest,
		bool forGpuProgram = false
	) override;
	void _makeProjectionMatrix(
		Ogre::Real left,
		Ogre::Real right,
		Ogre::Real bottom,
		Ogre::Real top,
		Ogre::Real nearPlane,
		Ogre::Real farPlane,
		Ogre::Matrix4& dest,
		bool forGpuProgram = false
	) override;
	void _makeOrthoMatrix(
		const Ogre::Radian& fovy,
		Ogre::Real aspect,
		Ogre::Real nearPlane,
		Ogre::Real farPlane,
		Ogre::Matrix4& dest,
		bool forGpuProgram = false
	) override;
	void _applyObliqueDepthProjection(Ogre::Matrix4& matrix, const Ogre::Plane& plane, bool forGpuProgram) override;
	void _setPolygonMode(Ogre::PolygonMode level) override;
	void _setTextureUnitFiltering(size_t unit, Ogre::FilterType ftype, Ogre::FilterOptions filter) override;
	void _setTextureLayerAnisotropy(size_t unit, unsigned int maxAnisotropy) override;
	void setVertexDeclaration(Ogre::VertexDeclaration* decl) override;
	void setVertexBufferBinding(Ogre::VertexBufferBinding* binding) override;
	void _render(const Ogre::RenderOperation& op) override;

	void bindGpuProgram(Ogre::GpuProgram* prg) override;
	void unbindGpuProgram(Ogre::GpuProgramType gptype) override;
	void bindGpuProgramParameters(Ogre::GpuProgramType gptype, Ogre::GpuProgramParametersSharedPtr params) override;
	void bindGpuProgramPassIterationParameters(Ogre::GpuProgramType gptype) override;

	void setClipPlanes(const Ogre::PlaneList& clipPlanes) override;
	void setClipPlane(Ogre::ushort index, Ogre::Real A, Ogre::Real B, Ogre::Real C, Ogre::Real D) override;
	void enableClipPlane(Ogre::ushort index, bool enable) override;
	void setScissorTest(
		bool enabled, size_t left = 0, size_t top = 0, size_t right = 800, size_t bottom = 600
	) override;
	void clearFrameBuffer(
		unsigned int buffers,
		const Ogre::ColourValue& colour = Ogre::ColourValue::Black,
		Ogre::Real depth = 1.0f,
		unsigned short stencil = 0
	) override;

	Ogre::Real getHorizontalTexelOffset() override;
	Ogre::Real getVerticalTexelOffset() override;
	Ogre::Real getMinimumDepthInputValue() override;
	Ogre::Real getMaximumDepthInputValue() override;

	void registerThread() override;
	void unregisterThread() override;
	void preExtraThreadsStarted() override;
	void postExtraThreadsStarted() override;

	void _present(Gpu::Swapchain swapchain, Gpu::Target source);
	void _releaseTarget(Gpu::Target released);
	void _readTarget(Gpu::Target source, std::span<std::byte> pixels);
	void _destroy(Gpu::Buffer buffer);
	void _destroy(Gpu::Texture texture);

	uint64_t _getFrameSerial() const { return frameSerial; }

	unsigned int getMaxVertexIndex() const { return 0xffffff; }
	bool getSoftwareVertexProcessing() const { return false; }
	bool getTextureSquareOnly() const { return false; }
	bool getSupportDepthBias() const { return true; }
	int getDepthBits() const;

private:
	struct Light
	{
		bool enabled = false;
		uint32_t type = 0;
		Ogre::ColourValue diffuse = Ogre::ColourValue::ZERO;
		Ogre::ColourValue specular = Ogre::ColourValue::ZERO;
		Ogre::Vector3 position = Ogre::Vector3::ZERO;
		Ogre::Vector3 direction = Ogre::Vector3::ZERO;
		float range = 0.0f;
		float falloff = 0.0f;
		float attenuation0 = 0.0f;
		float attenuation1 = 0.0f;
		float attenuation2 = 0.0f;
		float theta = 0.0f;
		float phi = 0.0f;
	};

	struct Stage
	{
		uint32_t colorOp;
		uint32_t colorArg1;
		uint32_t colorArg2;
		uint32_t colorArg0;
		uint32_t alphaOp;
		uint32_t alphaArg1;
		uint32_t alphaArg2;
		uint32_t alphaArg0;
		uint32_t texCoordIndex;
		uint32_t coordIndex = 0;
		uint32_t transformFlags = 0;
		uint32_t constant = 0;
		Ogre::Matrix4 transform = Ogre::Matrix4::IDENTITY;

		uint32_t addressU;
		uint32_t addressV;
		uint32_t magFilter;
		uint32_t minFilter;
		uint32_t mipFilter;
		uint32_t maxAnisotropy = 1;
		uint32_t borderColor = 0;
		float mipmapBias = 0.0f;

		OgreTexture* texture = nullptr;
		Ogre::TextureType textureType = Ogre::TEX_TYPE_2D;
		Ogre::TexCoordCalcMethod autoTexCoordType = Ogre::TEXCALC_NONE;
		const Ogre::Frustum* frustum = nullptr;
	};

	struct State
	{
		bool lighting = true;
		uint32_t ambient = 0;
		bool normalizeNormals = false;
		bool colorVertex = true;
		uint32_t ambientSource;
		uint32_t diffuseSource;
		uint32_t specularSource;
		uint32_t emissiveSource;
		bool specularEnable = false;

		Ogre::ColourValue materialDiffuse = Ogre::ColourValue::ZERO;
		Ogre::ColourValue materialAmbient = Ogre::ColourValue::ZERO;
		Ogre::ColourValue materialSpecular = Ogre::ColourValue::ZERO;
		Ogre::ColourValue materialEmissive = Ogre::ColourValue::ZERO;
		float materialPower = 0.0f;

		bool zEnable = true;
		bool zWrite = true;
		Gpu::Compare zFunc = Gpu::Compare::LessEqual;
		float depthBias = 0.0f;
		float slopeScaleDepthBias = 0.0f;

		uint32_t cullMode;
		bool alphaBlend = false;
		Gpu::BlendFactor sourceBlend = Gpu::BlendFactor::One;
		Gpu::BlendFactor destinationBlend = Gpu::BlendFactor::Zero;
		bool alphaTest = false;
		Gpu::Compare alphaFunc = Gpu::Compare::Always;
		uint32_t alphaRef = 0;
		Gpu::ColorMask colorWrite;
		uint32_t textureFactor = 0xffffffff;

		bool stencilEnable = false;
		bool twoSidedStencil = false;
		Gpu::Compare stencilFunc = Gpu::Compare::Always;
		uint32_t stencilRef = 0;
		Gpu::StencilOperation stencilFail = Gpu::StencilOperation::Keep;
		Gpu::StencilOperation stencilZFail = Gpu::StencilOperation::Keep;
		Gpu::StencilOperation stencilPass = Gpu::StencilOperation::Keep;
		Gpu::StencilOperation ccwStencilFail = Gpu::StencilOperation::Keep;
		Gpu::StencilOperation ccwStencilZFail = Gpu::StencilOperation::Keep;
		Gpu::StencilOperation ccwStencilPass = Gpu::StencilOperation::Keep;

		bool scissorTest = false;
		Gpu::Rect scissor;

		float pointSize = 1.0f;

		Ogre::Matrix4 world = Ogre::Matrix4::IDENTITY;
		Ogre::Matrix4 view = Ogre::Matrix4::IDENTITY;
		Ogre::Matrix4 projection = Ogre::Matrix4::IDENTITY;

		Gpu::Shader vertexShader;
		float programConstants[programConstantCount][4] = {};
	};

	void initConfigOptions();
	void refreshFSAAOptions();
	void initCapabilities();
	void setLight(size_t index, Ogre::Light* light);
	void beginRecording();
	void drawPrimitive(const Ogre::RenderOperation& op, Gpu::Topology primType, size_t primCount, uint32_t count);
	void flush();
	Gpu::PipelineDesc currentPipelineDesc() const;
	Gpu::Pipeline pipeline(const Gpu::PipelineDesc& pipelineDesc);
	Gpu::UniformBinding sceneBlock();
	Gpu::UniformBinding programBlock();
	Gpu::UniformBinding objectBlock(uint32_t present, const uint32_t texCoordComponents[texCoordSetCount]);
	Gpu::TextureBinding textureBinding(size_t unit);

	Gpu::Device& device;
	Ogre::ConfigOptionMap options;
	OgreHardwareBufferManager* hardwareBufferManager = nullptr;
	OgreGpuProgramManager* gpuProgramManager = nullptr;
	OgreRenderWindow* primaryWindow = nullptr;

	Gpu::Shader fixedFunctionVertex;
	Gpu::Shader fixedFunctionFragment;
	Gpu::Buffer defaults;

	State state;
	Stage stages[Gpu::maxTextures];
	Light lights[MAX_LIGHTS];
	unsigned short currentLights = 0;
	bool basicStatesInitialised = false;
	uint64_t frameSerial = 0;

	Ogre::VertexDeclaration* vertexDeclaration = nullptr;
	Ogre::VertexBufferBinding* vertexBufferBinding = nullptr;

	Gpu::Target target;
	uint32_t targetWidth = 0;
	uint32_t targetHeight = 0;
	uint32_t targetSamples = 1;
	bool frameOpen = false;
	Gpu::Pass pass;
	std::vector<Gpu::Draw> draws;
	std::vector<Gpu::Buffer> retiredBuffers;
	std::vector<Gpu::Texture> retiredTextures;
	Gpu::PipelineDesc lastPipelineDesc;
	Gpu::Pipeline lastPipeline;
	bool sceneValid = false;
	Gpu::UniformBinding lastScene;
	bool programValid = false;
	Gpu::UniformBinding lastProgram;
};

} // namespace RBX::Render

#endif // RENDERLIBNEW_OGRERENDERSYSTEM_H
