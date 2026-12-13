#ifndef RENDERLIB_G3DRENDERDEVICE_H
#define RENDERLIB_G3DRENDERDEVICE_H

#include "gpu/Device.h"
#include "renderlib/G3DTexture.h"
#include "renderlib/G3DVAR.h"
#include "renderlib/G3DVARArea.h"

#include <G3D/Array.h>
#include <G3D/Color3.h>
#include <G3D/Color4.h>
#include <G3D/CoordinateFrame.h>
#include <G3D/GCamera.h>
#include <G3D/GLight.h>
#include <G3D/Matrix4.h>
#include <G3D/MeshAlg.h>
#include <G3D/Rect2D.h>
#include <G3D/Vector2.h>
#include <G3D/Vector3.h>
#include <G3D/Vector4.h>
#include <cstdint>
#include <memory>
#include <span>
#include <vector>

namespace RBX {
class DrawPrimitives;
} // namespace RBX

namespace RBX::Render {

class G3DDraw;
class G3DFont;
class G3DSky;

class G3DRenderDevice
{
public:
	enum Primitive
	{
		LINES = G3D::MeshAlg::LINES,
		LINE_STRIP = G3D::MeshAlg::LINE_STRIP,
		TRIANGLES = G3D::MeshAlg::TRIANGLES,
		TRIANGLE_STRIP = G3D::MeshAlg::TRIANGLE_STRIP,
		TRIANGLE_FAN = G3D::MeshAlg::TRIANGLE_FAN,
		QUADS = G3D::MeshAlg::QUADS,
		QUAD_STRIP = G3D::MeshAlg::QUAD_STRIP,
		POINTS = G3D::MeshAlg::POINTS
	};

	enum
	{
		MAX_LIGHTS = 8
	};

	enum DepthTest
	{
		DEPTH_GREATER,
		DEPTH_LESS,
		DEPTH_GEQUAL,
		DEPTH_LEQUAL,
		DEPTH_NOTEQUAL,
		DEPTH_EQUAL,
		DEPTH_ALWAYS_PASS,
		DEPTH_NEVER_PASS,
		DEPTH_CURRENT
	};

	enum AlphaTest
	{
		ALPHA_GREATER,
		ALPHA_LESS,
		ALPHA_GEQUAL,
		ALPHA_LEQUAL,
		ALPHA_NOTEQUAL,
		ALPHA_EQUAL,
		ALPHA_ALWAYS_PASS,
		ALPHA_NEVER_PASS,
		ALPHA_CURRENT
	};

	enum StencilTest
	{
		STENCIL_GREATER,
		STENCIL_LESS,
		STENCIL_GEQUAL,
		STENCIL_LEQUAL,
		STENCIL_NOTEQUAL,
		STENCIL_EQUAL,
		STENCIL_ALWAYS_PASS,
		STENCIL_NEVER_PASS,
		STENCIL_CURRENT
	};

	enum BlendFunc
	{
		BLEND_SRC_ALPHA,
		BLEND_ONE_MINUS_SRC_ALPHA,
		BLEND_ONE,
		BLEND_ZERO,
		BLEND_SRC_COLOR,
		BLEND_DST_COLOR,
		BLEND_ONE_MINUS_SRC_COLOR,
		BLEND_CURRENT
	};

	enum BlendEq
	{
		BLENDEQ_MIN,
		BLENDEQ_MAX,
		BLENDEQ_ADD,
		BLENDEQ_SUBTRACT,
		BLENDEQ_REVERSE_SUBTRACT,
		BLENDEQ_CURRENT
	};

	enum StencilOp
	{
		STENCIL_INCR_WRAP,
		STENCIL_DECR_WRAP,
		STENCIL_KEEP,
		STENCIL_INCR,
		STENCIL_DECR,
		STENCIL_REPLACE,
		STENCIL_ZERO,
		STENCIL_INVERT,
		STENCILOP_CURRENT
	};

	enum CullFace
	{
		CULL_FRONT,
		CULL_BACK,
		CULL_NONE,
		CULL_CURRENT
	};

	enum ShadeMode
	{
		SHADE_FLAT,
		SHADE_SMOOTH,
		SHADE_CURRENT
	};

	enum CombineMode
	{
		TEX_REPLACE,
		TEX_BLEND,
		TEX_INTERPOLATE,
		TEX_ADD,
		TEX_MODULATE,
		TEX_ADD_SIGNED,
		TEX_SUBTRACT,
		TEX_DOT3_RGB,
		TEX_DOT3_RGBA,
		TEX_CURRENT
	};

	struct Window
	{
		Gpu::Target target;
		uint32_t width = 0;
		uint32_t height = 0;
		uint32_t samples = 1;
		bool alpha = false;
	};

	explicit G3DRenderDevice(Gpu::Device& device);
	G3DRenderDevice(const G3DRenderDevice&) = delete;
	G3DRenderDevice& operator=(const G3DRenderDevice&) = delete;
	~G3DRenderDevice();

	void init(const Window& window);
	void notifyResize(const Window& window);
	void cleanup();

	Gpu::Device& getDevice() const { return device; }

	const Window& window() const { return _window; }

	int width() const { return (int) _window.width; }

	int height() const { return (int) _window.height; }

	int getWidth() const { return width(); }

	int getHeight() const { return height(); }

	uint32_t numTextureUnits() const { return glMaxTextureUnits; }

	uint32_t numTextures() const { return MAX_TEXTURE_UNITS; }

	uint32_t numTextureCoords() const { return MAX_TEXTURE_UNITS; }

	void beginFrame();
	void endFrame();

	void pushState();
	void popState();
	void push2D();
	void push2D(const G3D::Rect2D& viewport);
	void pop2D();

	void clear(bool clearColor, bool clearDepth, bool clearStencil);

	void clear() { clear(true, true, true); }

	void setViewport(const G3D::Rect2D& v);

	G3D::Rect2D getViewport() const { return state.viewport; }

	void setColorClearValue(const G3D::Color4& c);
	void setDepthClearValue(double d);
	void setStencilClearValue(int s);

	void enableDepthWrite();
	void disableDepthWrite();
	void setDepthWrite(bool a);
	void enableColorWrite();
	void disableColorWrite();
	void setColorWrite(bool a);
	void enableAlphaWrite();
	void disableAlphaWrite();

	bool depthWrite() const { return state.depthWrite; }

	bool colorWrite() const { return state.colorWrite; }

	bool alphaWrite() const { return state.alphaWrite; }

	void setDepthTest(DepthTest test);
	void setAlphaTest(AlphaTest test, double reference);

	AlphaTest alphaTest() const { return state.alphaTest; }

	double alphaTestReference() const { return state.alphaReference; }

	void setStencilConstant(int reference);
	void setStencilTest(StencilTest test);
	void setStencilOp(
		StencilOp frontStencilFail,
		StencilOp frontZFail,
		StencilOp frontZPass,
		StencilOp backStencilFail,
		StencilOp backZFail,
		StencilOp backZPass
	);
	void setStencilOp(StencilOp fail, StencilOp zfail, StencilOp zpass);

	void setBlendFunc(BlendFunc src, BlendFunc dst, BlendEq eq = BLENDEQ_ADD);
	void setShadeMode(ShadeMode s);

	ShadeMode shadeMode() const { return state.shadeMode; }

	void setCullFace(CullFace f);
	void setPolygonOffset(double offset);
	void setLineWidth(double width);
	void setPointSize(double width);

	void setSpecularCoefficient(const G3D::Color3& c);
	void setSpecularCoefficient(float s);
	void setShininess(float s);

	void enableLighting();
	void disableLighting();
	void setAmbientLightColor(const G3D::Color4& color);
	void setAmbientLightColor(const G3D::Color3& color);
	void setLight(int i, const G3D::GLight& light);
	void setLight(int i, void* x);

	double getLightSaturation() const { return lightSaturation; }

	double getBrightScale() const { return brightScale; }

	void setColor(const G3D::Color4& color) { state.color = color; }

	void setColor(const G3D::Color3& color) { state.color = G3D::Color4(color, 1); }

	const G3D::Color4& color() const { return state.color; }

	void setNormal(const G3D::Vector3& normal);
	void setTexCoord(uint32_t unit, const G3D::Vector4& texCoord);
	void setTexCoord(uint32_t unit, const G3D::Vector2& texCoord);

	void setTexture(uint32_t unit, std::shared_ptr<G3DTexture> texture);
	void setTextureMatrix(uint32_t unit, const float* m);
	void setTextureMatrix(uint32_t unit, const G3D::CoordinateFrame& c);
	void setTextureCombineMode(uint32_t unit, CombineMode mode);
	void resetTextureUnit(uint32_t unit);
	void configureReflectionMap(uint32_t textureUnit, std::shared_ptr<G3DTexture> reflectionTexture);

	void setObjectToWorldMatrix(const G3D::CoordinateFrame& cFrame);
	const G3D::CoordinateFrame& getObjectToWorldMatrix() const { return state.matrices.objectToWorldMatrix; }

	void setCameraToWorldMatrix(const G3D::CoordinateFrame& cFrame);
	const G3D::CoordinateFrame& getCameraToWorldMatrix() const { return state.matrices.cameraToWorldMatrix; }

	void setProjectionMatrix(const G3D::Matrix4& P);
	G3D::Matrix4 getProjectionMatrix() const { return state.matrices.projectionMatrix; }

	G3D::CoordinateFrame getModelViewMatrix() const;
	void setProjectionAndCameraMatrix(const G3D::GCamera& camera);

	G3D::Vector4 project(const G3D::Vector3& v) const;
	G3D::Vector4 project(const G3D::Vector4& v) const;

	void beginPrimitive(Primitive p);
	void endPrimitive();
	void sendVertex(const G3D::Vector2& vertex);
	void sendVertex(const G3D::Vector3& vertex);
	void sendVertex(const G3D::Vector4& vertex);

	void beginIndexedPrimitives();
	void endIndexedPrimitives();
	void setVertexArray(const G3DVAR& v);
	void setNormalArray(const G3DVAR& v);
	void setTexCoordArray(unsigned int unit, const G3DVAR& v);

	template <class T>
	void sendIndices(Primitive primitive, int numIndices, const T* index)
	{
		internalSendIndices(primitive, sizeof(T), numIndices, index);
		countTriangles(primitive, numIndices);
	}

	template <class T>
	void sendIndices(Primitive primitive, const G3D::Array<T>& index)
	{
		sendIndices(primitive, index.size(), index.getCArray());
	}

	int getTriangleCount() const { return triangleCount; }

	uint32_t debugNumMajorOpenGLStateChanges() const { return mDebugNumMajorOpenGLStateChanges; }

	uint32_t debugNumMinorOpenGLStateChanges() const { return mDebugNumMinorOpenGLStateChanges; }

	uint32_t debugNumMajorStateChanges() const { return mDebugNumMajorStateChanges; }

	uint32_t debugNumMinorStateChanges() const { return mDebugNumMinorStateChanges; }

	uint32_t debugNumPushStateCalls() const { return mDebugPushStateCalls; }

	void majStateChange(int inc = 1) { mDebugNumMajorStateChanges += inc; }

	void minStateChange(int inc = 1) { mDebugNumMinorStateChanges += inc; }

	void majGLStateChange(int inc = 1) { mDebugNumMajorOpenGLStateChanges += inc; }

	void minGLStateChange(int inc = 1) { mDebugNumMinorOpenGLStateChanges += inc; }

private:
	friend class G3DDraw;
	friend class G3DFont;
	friend class G3DSky;
	friend class RBX::DrawPrimitives;

	enum
	{
		MAX_TEXTURE_UNITS = 8
	};

	struct Vertex
	{
		G3D::Vector4 position;
		G3D::Vector3 normal;
		G3D::Color4 color;
		G3D::Vector2 texCoord;
	};

	class RenderState
	{
	public:
		class TextureUnit
		{
		public:
			G3D::Vector4 texCoord;
			std::shared_ptr<G3DTexture> texture;
			float textureMatrix[16];
			CombineMode combineMode;
			float LODBias;

			TextureUnit();

			bool operator==(const TextureUnit& other) const;
		};

		class Lights
		{
		public:
			G3D::GLight light[MAX_LIGHTS];
			bool lightEnabled[MAX_LIGHTS];
			bool twoSidedLighting;
			G3D::Color4 ambient;
			bool lighting;
			bool changed;

			Lights() : changed(true) {}
		};

		class Stencil
		{
		public:
			StencilTest stencilTest;
			int stencilReference;
			int stencilClear;
			StencilOp frontStencilFail;
			StencilOp frontStencilZFail;
			StencilOp frontStencilZPass;
			StencilOp backStencilFail;
			StencilOp backStencilZFail;
			StencilOp backStencilZPass;

			bool operator==(const Stencil& other) const = default;
		};

		class Matrices
		{
		public:
			G3D::CoordinateFrame objectToWorldMatrix;
			G3D::CoordinateFrame cameraToWorldMatrix;
			G3D::CoordinateFrame cameraToWorldMatrixInverse;
			G3D::Matrix4 projectionMatrix;
			bool changed;

			Matrices() : changed(true) {}
		};

		Lights lights;
		G3D::Rect2D viewport;
		bool depthWrite;
		bool colorWrite;
		bool alphaWrite;
		DepthTest depthTest;
		AlphaTest alphaTest;
		double alphaReference;
		double depthClear;
		G3D::Color4 colorClear;
		CullFace cullFace;
		Stencil stencil;
		BlendFunc srcBlendFunc;
		BlendFunc dstBlendFunc;
		BlendEq blendEq;
		ShadeMode shadeMode;
		double polygonOffset;
		G3D::Color3 specular;
		double shininess;
		double lineWidth;
		double pointSize;
		G3D::Color4 color;
		G3D::Vector3 normal;
		int highestTextureUnitThatChanged;
		TextureUnit textureUnit[MAX_TEXTURE_UNITS];
		Matrices matrices;

		void touchedTextureUnit(int u)
		{
			highestTextureUnitThatChanged = highestTextureUnitThatChanged > u ? highestTextureUnitThatChanged : u;
		}

		RenderState(int width = 1, int height = 1, int highestTextureUnitThatChanged = MAX_TEXTURE_UNITS);
	};

	struct EyeLight
	{
		G3D::Vector4 position;
		G3D::Color3 diffuse;
		G3D::Color3 specular;
		G3D::Vector3 spotDirection;
		float spotCutoff;
		float attenuation[3];
	};

	void setState(const RenderState& newState);
	void setLight(int i, const G3D::GLight* light, bool force);
	void forceSetTextureMatrix(int unit, const float* m);
	void setTextureLODBias(uint32_t unit, float bias);
	void _setStencilTest(StencilTest test, int reference);
	void setVARAreaFromVAR(const G3DVAR& v);
	void countTriangles(Primitive primitive, int numVertices);
	void internalSendIndices(Primitive primitive, size_t indexSize, int numIndices, const void* index);

	void setFramebuffer() { majStateChange(); }

	void disableClip2D() { minStateChange(); }

	void setDrawBuffer() { minStateChange(); }

	void setRenderMode() { minStateChange(); }

	void disableTwoSidedLighting() { minStateChange(); }

	void setDepthRange() { majStateChange(); }

	void setVertexAndPixelShader() { majStateChange(); }

	void setShader() { majStateChange(); }

	void setVertexProgram() { majStateChange(); }

	void setPixelProgram() { majStateChange(); }

	static Gpu::VertexLayout immediateLayout();

	void resetState();
	Vertex vertex(const G3D::Vector4& position) const;
	G3D::Vector2 transformTexCoord(const G3D::Vector4& texCoord) const;
	void endPrimitive(const Gpu::Draw& draw, bool sampleDepth);
	void sendPrimitive(
		Primitive primitive, std::span<const Vertex> vertices, Gpu::Draw draw = {}, bool sampleDepth = false
	);
	void sendLines(Primitive primitive, std::span<const Vertex> vertices);
	void submit(const Gpu::Draw& draw, bool sampleDepth);
	void flush();
	Gpu::PipelineDesc currentPipelineDesc() const;
	Gpu::Shader fragmentShader() const;
	Gpu::Pipeline pipeline(const Gpu::PipelineDesc& pipelineDesc);
	Gpu::UniformBinding sceneBlock();
	Gpu::UniformBinding objectBlock();
	Gpu::TextureBinding textureBinding(uint32_t unit);
	Gpu::Buffer arrayBuffer(const G3DVAR& v, uint32_t& offset);

	Gpu::Device& device;
	Window _window;
	double lightSaturation;
	int beginEndFrame;
	Primitive currentPrimitive;
	int currentPrimitiveVertexCount;
	G3DVARAreaRef currentVARArea;
	int triangleCount;
	uint32_t mDebugNumMajorOpenGLStateChanges;
	uint32_t mDebugNumMinorOpenGLStateChanges;
	uint32_t mDebugNumMajorStateChanges;
	uint32_t mDebugNumMinorStateChanges;
	uint32_t mDebugPushStateCalls;
	bool inPrimitive;
	bool inIndexedPrimitive;
	RenderState state;
	G3D::Array<RenderState> stateStack;
	double brightScale;
	bool reflectionMap[MAX_TEXTURE_UNITS];
	EyeLight eyeLight[MAX_LIGHTS];
	G3D::Color3 eyeAmbient;
	static constexpr uint32_t glMaxTextureUnits = 4;
	bool glStencilTestEnabled;
	StencilTest glStencilFunction;
	int glStencilReference;
	G3D::Vector3 glNormal;
	G3D::Color3 glSpecular;
	float glShininess;
	std::vector<Vertex> primitiveVertices;
	G3DVAR vertexArray;
	G3DVAR normalArray;
	G3DVAR texCoordArray;
	uint64_t frameSerial;
	Gpu::Shader immediateVertex;
	Gpu::Shader litVertex;
	Gpu::Shader volumeVertex;
	Gpu::Shader lineVertex;
	Gpu::Shader modulateFragment;
	Gpu::Shader reflectFragment;
	Gpu::Shader lineFragment;
	Gpu::PipelineDesc lastPipelineDesc;
	Gpu::Pipeline lastPipeline;
	bool sceneValid;
	Gpu::UniformBinding lastScene;

	Gpu::Pass pass;
	bool passPending;
	bool passSampleDepth;
	std::vector<Gpu::Draw> draws;
	std::vector<std::shared_ptr<G3DTexture>> passTextures;
};

} // namespace RBX::Render

#endif // RENDERLIB_G3DRENDERDEVICE_H
