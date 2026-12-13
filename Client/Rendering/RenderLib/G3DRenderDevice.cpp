#include "renderlib/G3DRenderDevice.h"

#include <G3D/debugAssert.h>
#include <G3D/g3dmath.h>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <shaders/fragmentLine.h>
#include <shaders/fragmentModulate.h>
#include <shaders/fragmentReflect.h>
#include <shaders/vertexImmediate.h>
#include <shaders/vertexLine.h>
#include <shaders/vertexLit.h>
#include <shaders/vertexVolume.h>

namespace RBX::Render {

namespace {

constexpr uint32_t lineCornerCount = 6;
constexpr float glMaxShininess = 128.0f;

struct LightBlock
{
	float position[4];
	float diffuse[4];
	float specular[4];
	float spot[4];
	float attenuation[4];
};

struct SceneBlock
{
	float ambient[4];
	uint32_t lightCount;
	uint32_t lighting;
	uint32_t padding[2];
	float cameraRotation[16];
	LightBlock lights[G3DRenderDevice::MAX_LIGHTS];
};

struct ObjectBlock
{
	float modelViewProjection[16];
	float modelView[16];
	float color[4];
	float normal[4];
	float texCoord[4];
	float specular[3];
	float shininess;
	uint32_t alphaFunction;
	float alphaReference;
	float viewport[2];
	float lineWidth;
	uint32_t multisample;
};

static_assert(sizeof(SceneBlock) <= Gpu::sharedBlockSize);
static_assert(sizeof(ObjectBlock) <= Gpu::drawBlockSize);

std::atomic<uint64_t> frameCounter = 0;

Gpu::Compare toCompare(int test)
{
	static const Gpu::Compare compare[] = {
		Gpu::Compare::Greater,
		Gpu::Compare::Less,
		Gpu::Compare::GreaterEqual,
		Gpu::Compare::LessEqual,
		Gpu::Compare::NotEqual,
		Gpu::Compare::Equal,
		Gpu::Compare::Always,
		Gpu::Compare::Never,
	};

	return compare[test];
}

Gpu::BlendFactor toBlendFactor(G3DRenderDevice::BlendFunc f)
{
	switch (f) {
	case G3DRenderDevice::BLEND_SRC_ALPHA:
		return Gpu::BlendFactor::SourceAlpha;

	case G3DRenderDevice::BLEND_ONE_MINUS_SRC_ALPHA:
		return Gpu::BlendFactor::InverseSourceAlpha;

	case G3DRenderDevice::BLEND_ONE:
		return Gpu::BlendFactor::One;

	case G3DRenderDevice::BLEND_ZERO:
		return Gpu::BlendFactor::Zero;

	case G3DRenderDevice::BLEND_SRC_COLOR:
		return Gpu::BlendFactor::SourceColor;

	case G3DRenderDevice::BLEND_DST_COLOR:
		return Gpu::BlendFactor::DestinationColor;

	case G3DRenderDevice::BLEND_ONE_MINUS_SRC_COLOR:
		return Gpu::BlendFactor::InverseSourceColor;

	default:
		debugAssertM(false, "Fell through switch");
		return Gpu::BlendFactor::Zero;
	}
}

Gpu::StencilOperation toStencilOperation(G3DRenderDevice::StencilOp op)
{
	switch (op) {
	case G3DRenderDevice::STENCIL_KEEP:
		return Gpu::StencilOperation::Keep;

	case G3DRenderDevice::STENCIL_ZERO:
		return Gpu::StencilOperation::Zero;

	case G3DRenderDevice::STENCIL_REPLACE:
		return Gpu::StencilOperation::Replace;

	case G3DRenderDevice::STENCIL_INVERT:
		return Gpu::StencilOperation::Invert;

	case G3DRenderDevice::STENCIL_INCR_WRAP:
		return Gpu::StencilOperation::IncrementWrap;

	case G3DRenderDevice::STENCIL_INCR:
		return Gpu::StencilOperation::IncrementClamp;

	case G3DRenderDevice::STENCIL_DECR_WRAP:
		return Gpu::StencilOperation::DecrementWrap;

	case G3DRenderDevice::STENCIL_DECR:
		return Gpu::StencilOperation::DecrementClamp;

	default:
		debugAssertM(false, "Fell through switch");
		return Gpu::StencilOperation::Keep;
	}
}

Gpu::Cull toCull(G3DRenderDevice::CullFace f)
{
	switch (f) {
	case G3DRenderDevice::CULL_FRONT:
		return Gpu::Cull::Front;

	case G3DRenderDevice::CULL_BACK:
		return Gpu::Cull::Back;

	default:
		return Gpu::Cull::None;
	}
}

G3D::Matrix4 clipSpace(G3D::Matrix4 projection)
{
	for (int c = 0; c < 4; c++) {
		projection[2][c] = (projection[2][c] + projection[3][c]) * 0.5f;
	}

	return projection;
}

uint32_t triangulatedCount(G3DRenderDevice::Primitive primitive, uint32_t count)
{
	switch (primitive) {
	case G3DRenderDevice::TRIANGLES:
		return count / 3 * 3;

	case G3DRenderDevice::TRIANGLE_STRIP:
	case G3DRenderDevice::TRIANGLE_FAN:
		return count >= 3 ? (count - 2) * 3 : 0;

	case G3DRenderDevice::QUADS:
		return count / 4 * 6;

	case G3DRenderDevice::QUAD_STRIP:
		return count >= 4 ? (count / 2 - 1) * 6 : 0;

	default:
		debugAssertM(false, "Unsupported primitive");
		return 0;
	}
}

template <class Emit>
void triangulate(G3DRenderDevice::Primitive primitive, uint32_t count, Emit emit)
{
	switch (primitive) {
	case G3DRenderDevice::TRIANGLES:
		for (uint32_t i = 0; i + 2 < count; i += 3) {
			emit(i);
			emit(i + 1);
			emit(i + 2);
		}
		break;

	case G3DRenderDevice::TRIANGLE_STRIP:
		for (uint32_t i = 0; i + 2 < count; i++) {
			emit((i & 1) ? i + 1 : i);
			emit((i & 1) ? i : i + 1);
			emit(i + 2);
		}
		break;

	case G3DRenderDevice::TRIANGLE_FAN:
		for (uint32_t i = 1; i + 1 < count; i++) {
			emit(0);
			emit(i);
			emit(i + 1);
		}
		break;

	case G3DRenderDevice::QUADS:
		for (uint32_t i = 0; i + 3 < count; i += 4) {
			emit(i);
			emit(i + 1);
			emit(i + 3);
			emit(i + 1);
			emit(i + 2);
			emit(i + 3);
		}
		break;

	case G3DRenderDevice::QUAD_STRIP:
		for (uint32_t i = 0; i + 3 < count; i += 2) {
			emit(i);
			emit(i + 1);
			emit(i + 2);
			emit(i + 1);
			emit(i + 3);
			emit(i + 2);
		}
		break;

	default:
		break;
	}
}

template <class Index>
void copyIndices(G3DRenderDevice::Primitive primitive, uint32_t count, const void* source, std::byte* target)
{
	const Index* from = static_cast<const Index*>(source);
	Index* to = reinterpret_cast<Index*>(target);

	if (primitive == G3DRenderDevice::TRIANGLES) {
		std::memcpy(to, from, triangulatedCount(primitive, count) * sizeof(Index));
		return;
	}

	triangulate(primitive, count, [&](uint32_t i) { *to++ = from[i]; });
}

} // namespace

G3DRenderDevice::RenderState::TextureUnit::TextureUnit() : texture(nullptr), LODBias(0)
{
	texCoord = G3D::Vector4(0, 0, 0, 1);
	combineMode = TEX_MODULATE;

	std::memset(textureMatrix, 0, sizeof(float) * 16);
	for (int i = 0; i < 4; ++i) {
		textureMatrix[i + i * 4] = (float) 1.0;
	}
}

bool G3DRenderDevice::RenderState::TextureUnit::operator==(const TextureUnit& other) const
{
	return (texCoord == other.texCoord) && (texture == other.texture) &&
		   (std::memcmp(textureMatrix, other.textureMatrix, sizeof(float) * 16) == 0) &&
		   (combineMode == other.combineMode) && (LODBias == other.LODBias);
}

G3DRenderDevice::RenderState::RenderState(int width, int height, int htutc)
	: viewport(G3D::Rect2D::xywh(0, 0, width, height)), depthWrite(true), colorWrite(true), alphaWrite(false),
	  depthTest(DEPTH_LEQUAL), alphaTest(ALPHA_ALWAYS_PASS), alphaReference(0.0)
{
	lights.twoSidedLighting = false;

	srcBlendFunc = BLEND_ONE;
	dstBlendFunc = BLEND_ZERO;
	blendEq = BLENDEQ_ADD;

	stencil.stencilTest = STENCIL_ALWAYS_PASS;
	stencil.stencilReference = 0;
	stencil.frontStencilFail = STENCIL_KEEP;
	stencil.frontStencilZFail = STENCIL_KEEP;
	stencil.frontStencilZPass = STENCIL_KEEP;
	stencil.backStencilFail = STENCIL_KEEP;
	stencil.backStencilZFail = STENCIL_KEEP;
	stencil.backStencilZPass = STENCIL_KEEP;

	polygonOffset = 0;
	lineWidth = 1;
	pointSize = 1;

	shininess = 15;
	specular = G3D::Color3::white() * 0.8f;

	lights.ambient = G3D::Color4(0.25f, 0.25f, 0.25f, 1.0f);

	lights.lighting = false;
	color = G3D::Color4(1, 1, 1, 1);
	normal = G3D::Vector3(0, 0, 0);

	matrices.objectToWorldMatrix = G3D::CoordinateFrame();
	matrices.cameraToWorldMatrix = G3D::CoordinateFrame();
	matrices.cameraToWorldMatrixInverse = G3D::CoordinateFrame();

	stencil.stencilClear = 0;
	depthClear = 1;
	colorClear = G3D::Color4(0, 0, 0, 1);

	shadeMode = SHADE_FLAT;

	for (int i = 0; i < MAX_LIGHTS; ++i) {
		lights.lightEnabled[i] = false;
	}

	double aspect;
	aspect = (double) viewport.width() / viewport.height();

	matrices.projectionMatrix = G3D::Matrix4::perspectiveProjection(-aspect, aspect, -1, 1, 0.1f, 100.0f);

	cullFace = CULL_BACK;

	highestTextureUnitThatChanged = htutc;
}

G3DRenderDevice::G3DRenderDevice(Gpu::Device& device)
	: device(device), lightSaturation(1.0), beginEndFrame(0), currentPrimitive(TRIANGLES),
	  currentPrimitiveVertexCount(0), triangleCount(0), mDebugNumMajorOpenGLStateChanges(0),
	  mDebugNumMinorOpenGLStateChanges(0), mDebugNumMajorStateChanges(0), mDebugNumMinorStateChanges(0),
	  mDebugPushStateCalls(0), inPrimitive(false), inIndexedPrimitive(false), brightScale(1.0), reflectionMap(),
	  eyeLight(), glStencilTestEnabled(false), glStencilFunction(STENCIL_ALWAYS_PASS), glStencilReference(0),
	  glNormal(0, 0, 1), glSpecular(G3D::Color3::black()), glShininess(0.0f), frameSerial(0), sceneValid(false),
	  passPending(false), passSampleDepth(false)
{
	immediateVertex = device.shader({::vertexImmediate, ::vertexImmediate_sizeInBytes / sizeof(uint32_t)});
	litVertex = device.shader({::vertexLit, ::vertexLit_sizeInBytes / sizeof(uint32_t)});
	volumeVertex = device.shader({::vertexVolume, ::vertexVolume_sizeInBytes / sizeof(uint32_t)});
	lineVertex = device.shader({::vertexLine, ::vertexLine_sizeInBytes / sizeof(uint32_t)});
	modulateFragment = device.shader({::fragmentModulate, ::fragmentModulate_sizeInBytes / sizeof(uint32_t)});
	reflectFragment = device.shader({::fragmentReflect, ::fragmentReflect_sizeInBytes / sizeof(uint32_t)});
	lineFragment = device.shader({::fragmentLine, ::fragmentLine_sizeInBytes / sizeof(uint32_t)});

	pass.clearColor = false;
	pass.clearDepth = false;
	pass.clearStencil = false;
}

G3DRenderDevice::~G3DRenderDevice() = default;

void G3DRenderDevice::init(const Window& window)
{
	_window = window;

	resetState();

	if (window.alpha) {
		enableAlphaWrite();
	}
}

void G3DRenderDevice::notifyResize(const Window& window)
{
	_window = window;
}

void G3DRenderDevice::cleanup()
{
	G3DVARArea::cleanupAllVARAreas(device);
}

void G3DRenderDevice::resetState()
{
	state = RenderState(getWidth(), getHeight(), G3D::iMax((int) numTextures(), (int) numTextureCoords()) - 1);

	glStencilTestEnabled = false;
	glStencilFunction = STENCIL_ALWAYS_PASS;
	glStencilReference = 0;
	eyeAmbient = G3D::Color3(state.lights.ambient.r, state.lights.ambient.g, state.lights.ambient.b);

	for (int i = 0; i < MAX_LIGHTS; ++i) {
		setLight(i, nullptr, true);
	}
	glNormal = G3D::Vector3::zero();

	setShininess(state.shininess);
	setSpecularCoefficient(state.specular);

	sceneValid = false;
}

void G3DRenderDevice::beginFrame()
{
	device.beginFrame();
	G3DVARArea::freeRetired(device);
	frameSerial = ++frameCounter;
	sceneValid = false;

	mDebugNumMajorOpenGLStateChanges = 0;
	mDebugNumMinorOpenGLStateChanges = 0;
	mDebugNumMajorStateChanges = 0;
	mDebugNumMinorStateChanges = 0;
	mDebugPushStateCalls = 0;

	++beginEndFrame;
	triangleCount = 0;
	debugAssertM(beginEndFrame == 1, "Mismatched calls to beginFrame/endFrame");
	pushState();
}

void G3DRenderDevice::endFrame()
{
	--beginEndFrame;
	debugAssertM(beginEndFrame == 0, "Mismatched calls to beginFrame/endFrame");

	popState();

	debugAssertM(stateStack.size() == 0, "Missing RenderDevice::popState or RenderDevice::pop2D.");

	flush();
	device.endFrame();
}

void G3DRenderDevice::pushState()
{
	debugAssert(!inPrimitive);

	stateStack.push(state);

	state.lights.changed = false;
	state.matrices.changed = false;
	state.highestTextureUnitThatChanged = -1;

	mDebugPushStateCalls += 1;
}

void G3DRenderDevice::popState()
{
	debugAssert(!inPrimitive);
	debugAssertM(stateStack.size() > 0, "More calls to RenderDevice::pushState() than RenderDevice::popState().");
	setState(stateStack.last());
	stateStack.popDiscard();
}

void G3DRenderDevice::push2D()
{
	push2D(getViewport());
}

void G3DRenderDevice::push2D(const G3D::Rect2D& viewport)
{
	pushState();

	setFramebuffer();
	setDepthTest(DEPTH_ALWAYS_PASS);
	disableLighting();
	setCullFace(CULL_NONE);
	disableDepthWrite();
	setViewport(viewport);
	setObjectToWorldMatrix(G3D::CoordinateFrame());

	setCameraToWorldMatrix(G3D::CoordinateFrame());

	setProjectionMatrix(
		G3D::Matrix4::orthogonalProjection(
			viewport.x0(), viewport.x0() + viewport.width(), viewport.y0() + viewport.height(), viewport.y0(), -1, 1
		)
	);
}

void G3DRenderDevice::pop2D()
{
	popState();
}

void G3DRenderDevice::setState(const RenderState& newState)
{
	setViewport(newState.viewport);

	disableClip2D();

	if (newState.depthWrite) {
		enableDepthWrite();
	}
	else {
		disableDepthWrite();
	}

	if (newState.colorWrite) {
		enableColorWrite();
	}
	else {
		disableColorWrite();
	}

	if (newState.alphaWrite) {
		enableAlphaWrite();
	}
	else {
		disableAlphaWrite();
	}

	setDrawBuffer();

	setShadeMode(newState.shadeMode);
	setDepthTest(newState.depthTest);

	if (newState.stencil != state.stencil) {
		setStencilConstant(newState.stencil.stencilReference);

		setStencilTest(newState.stencil.stencilTest);

		setStencilOp(
			newState.stencil.frontStencilFail,
			newState.stencil.frontStencilZFail,
			newState.stencil.frontStencilZPass,
			newState.stencil.backStencilFail,
			newState.stencil.backStencilZFail,
			newState.stencil.backStencilZPass
		);

		setStencilClearValue(newState.stencil.stencilClear);
	}

	setDepthClearValue(newState.depthClear);

	setColorClearValue(newState.colorClear);

	setAlphaTest(newState.alphaTest, newState.alphaReference);

	setBlendFunc(newState.srcBlendFunc, newState.dstBlendFunc, newState.blendEq);

	setRenderMode();
	setPolygonOffset(newState.polygonOffset);
	setLineWidth(newState.lineWidth);
	setPointSize(newState.pointSize);

	setSpecularCoefficient(newState.specular);
	setShininess(newState.shininess);

	if (state.lights.changed) {
		if (newState.lights.lighting) {
			enableLighting();
		}
		else {
			disableLighting();
		}

		disableTwoSidedLighting();

		setAmbientLightColor(newState.lights.ambient);

		for (int i = 0; i < MAX_LIGHTS; ++i) {
			if (newState.lights.lightEnabled[i]) {
				setLight(i, newState.lights.light[i]);
			}
			else {
				setLight(i, nullptr);
			}
		}
	}

	setColor(newState.color);
	setNormal(newState.normal);

	for (int u = state.highestTextureUnitThatChanged; u >= 0; --u) {
		if (newState.textureUnit[u] != state.textureUnit[u]) {
			if (u < (int) numTextures()) {
				setTexture(u, newState.textureUnit[u].texture);

				if (u < (int) numTextureUnits()) {
					setTextureCombineMode(u, newState.textureUnit[u].combineMode);
					setTextureMatrix(u, newState.textureUnit[u].textureMatrix);

					setTextureLODBias(u, newState.textureUnit[u].LODBias);
				}
			}
			setTexCoord(u, newState.textureUnit[u].texCoord);
		}
	}

	setCullFace(newState.cullFace);

	setDepthRange();

	if (state.matrices.changed) {
		if (newState.matrices.cameraToWorldMatrix != state.matrices.cameraToWorldMatrix) {
			setCameraToWorldMatrix(newState.matrices.cameraToWorldMatrix);
		}

		if (newState.matrices.objectToWorldMatrix != state.matrices.objectToWorldMatrix) {
			setObjectToWorldMatrix(newState.matrices.objectToWorldMatrix);
		}

		setProjectionMatrix(newState.matrices.projectionMatrix);
	}

	setVertexAndPixelShader();
	setShader();
	setVertexProgram();
	setPixelProgram();

	state.highestTextureUnitThatChanged = newState.highestTextureUnitThatChanged;
	state.matrices.changed = newState.matrices.changed;
	state.lights.changed = newState.lights.changed;
}

void G3DRenderDevice::clear(bool clearColor, bool clearDepth, bool clearStencil)
{
	debugAssert(!inPrimitive);
	majStateChange();
	majGLStateChange();

	pushState();
	if (clearColor) {
		enableColorWrite();
	}

	if (clearDepth) {
		enableDepthWrite();
	}

	if (clearStencil) {
		minGLStateChange();
		minStateChange();
	}

	minGLStateChange();
	minStateChange();
	popState();

	if (!draws.empty()) {
		flush();
	}

	if (clearColor) {
		pass.clearColor = true;
		pass.color[0] = state.colorClear.r;
		pass.color[1] = state.colorClear.g;
		pass.color[2] = state.colorClear.b;
		pass.color[3] = state.colorClear.a;
	}

	if (clearDepth) {
		pass.clearDepth = true;
		pass.depth = (float) state.depthClear;
	}

	if (clearStencil) {
		pass.clearStencil = true;
		pass.stencil = (uint32_t) state.stencil.stencilClear;
	}

	passPending = true;
	passSampleDepth = false;
}

void G3DRenderDevice::setStencilClearValue(int s)
{
	debugAssert(!inPrimitive);
	minStateChange();
	if (state.stencil.stencilClear != s) {
		minGLStateChange();
		state.stencil.stencilClear = s;
	}
}

void G3DRenderDevice::setDepthClearValue(double d)
{
	minStateChange();
	debugAssert(!inPrimitive);
	if (state.depthClear != d) {
		minGLStateChange();
		state.depthClear = d;
	}
}

void G3DRenderDevice::setColorClearValue(const G3D::Color4& c)
{
	debugAssert(!inPrimitive);
	minStateChange();
	if (state.colorClear != c) {
		minGLStateChange();
		state.colorClear = c;
	}
}

void G3DRenderDevice::setViewport(const G3D::Rect2D& v)
{
	minStateChange();
	if (state.viewport != v) {
		debugAssertM(
			v == G3D::Rect2D::xywh(0, 0, width(), height()), "Viewports other than the full window are unsupported"
		);
		state.viewport = v;
		minGLStateChange();
	}
}

void G3DRenderDevice::enableDepthWrite()
{
	debugAssert(!inPrimitive);
	minStateChange();
	if (!state.depthWrite) {
		minGLStateChange();
		state.depthWrite = true;
	}
}

void G3DRenderDevice::disableDepthWrite()
{
	debugAssert(!inPrimitive);
	minStateChange();
	if (state.depthWrite) {
		minGLStateChange();
		state.depthWrite = false;
	}
}

void G3DRenderDevice::setDepthWrite(bool a)
{
	if (a) {
		enableDepthWrite();
	}
	else {
		disableDepthWrite();
	}
}

void G3DRenderDevice::enableColorWrite()
{
	debugAssert(!inPrimitive);
	minStateChange();
	if (!state.colorWrite) {
		minGLStateChange();
		state.colorWrite = true;
	}
}

void G3DRenderDevice::disableColorWrite()
{
	debugAssert(!inPrimitive);
	minStateChange();
	if (state.colorWrite) {
		minGLStateChange();
		state.colorWrite = false;
	}
}

void G3DRenderDevice::setColorWrite(bool a)
{
	if (a) {
		enableColorWrite();
	}
	else {
		disableColorWrite();
	}
}

void G3DRenderDevice::enableAlphaWrite()
{
	debugAssert(!inPrimitive);
	minStateChange();
	if (!state.alphaWrite) {
		minGLStateChange();
		state.alphaWrite = true;
	}
}

void G3DRenderDevice::disableAlphaWrite()
{
	debugAssert(!inPrimitive);
	minStateChange();
	if (state.alphaWrite) {
		minGLStateChange();
		state.alphaWrite = false;
	}
}

void G3DRenderDevice::setDepthTest(DepthTest test)
{
	debugAssert(!inPrimitive);

	minStateChange();

	if (test == DEPTH_CURRENT) {
		return;
	}

	if (state.depthTest != test) {
		minGLStateChange();
		if (test != DEPTH_ALWAYS_PASS) {
			minStateChange();
			minGLStateChange();
		}

		state.depthTest = test;
	}
}

void G3DRenderDevice::setAlphaTest(AlphaTest test, double reference)
{
	debugAssert(!inPrimitive);

	minStateChange();

	if (test == ALPHA_CURRENT) {
		return;
	}

	if ((state.alphaTest != test) || (state.alphaReference != reference)) {
		minGLStateChange();

		state.alphaTest = test;
		state.alphaReference = reference;
	}
}

void G3DRenderDevice::_setStencilTest(StencilTest test, int reference)
{
	if (test == STENCIL_CURRENT) {
		return;
	}

	glStencilFunction = test;
	glStencilReference = reference;
	minGLStateChange(4);
}

void G3DRenderDevice::setStencilConstant(int reference)
{
	minStateChange();

	debugAssert(!inPrimitive);
	if (state.stencil.stencilReference != reference) {
		state.stencil.stencilReference = reference;
		_setStencilTest(state.stencil.stencilTest, reference);
		minStateChange();
	}
}

void G3DRenderDevice::setStencilTest(StencilTest test)
{
	minStateChange();

	if (test == STENCIL_CURRENT) {
		return;
	}

	debugAssert(!inPrimitive);

	if (state.stencil.stencilTest != test) {
		glStencilTestEnabled = true;

		if (test == STENCIL_ALWAYS_PASS) {
			if ((state.stencil.frontStencilFail == STENCIL_KEEP) && (state.stencil.frontStencilZFail == STENCIL_KEEP) &&
				(state.stencil.frontStencilZPass == STENCIL_KEEP) && (state.stencil.backStencilFail == STENCIL_KEEP) &&
				(state.stencil.backStencilZFail == STENCIL_KEEP) && (state.stencil.backStencilZPass == STENCIL_KEEP)) {
				minGLStateChange();
				glStencilTestEnabled = false;
			}
		}
		else {
			_setStencilTest(test, state.stencil.stencilReference);
		}

		state.stencil.stencilTest = test;
	}
}

void G3DRenderDevice::setStencilOp(
	StencilOp frontStencilFail,
	StencilOp frontZFail,
	StencilOp frontZPass,
	StencilOp backStencilFail,
	StencilOp backZFail,
	StencilOp backZPass
)
{
	minStateChange();

	if (frontStencilFail == STENCILOP_CURRENT) {
		frontStencilFail = state.stencil.frontStencilFail;
	}

	if (frontZFail == STENCILOP_CURRENT) {
		frontZFail = state.stencil.frontStencilZFail;
	}

	if (frontZPass == STENCILOP_CURRENT) {
		frontZPass = state.stencil.frontStencilZPass;
	}

	if (backStencilFail == STENCILOP_CURRENT) {
		backStencilFail = state.stencil.backStencilFail;
	}

	if (backZFail == STENCILOP_CURRENT) {
		backZFail = state.stencil.backStencilZFail;
	}

	if (backZPass == STENCILOP_CURRENT) {
		backZPass = state.stencil.backStencilZPass;
	}

	if ((frontStencilFail != state.stencil.frontStencilFail) || (frontZFail != state.stencil.frontStencilZFail) ||
		(frontZPass != state.stencil.frontStencilZPass) || (backStencilFail != state.stencil.backStencilFail) ||
		(backZFail != state.stencil.backStencilZFail) || (backZPass != state.stencil.backStencilZPass)) {
		minGLStateChange(4);

		if ((frontStencilFail == STENCIL_KEEP) && (frontZPass == STENCIL_KEEP) && (frontZFail == STENCIL_KEEP) &&
			(backStencilFail == STENCIL_KEEP) && (backZPass == STENCIL_KEEP) && (backZFail == STENCIL_KEEP)) {
			if (state.stencil.stencilTest == STENCIL_ALWAYS_PASS) {
				glStencilTestEnabled = false;
			}
		}
		else {
			if (state.stencil.stencilTest == STENCIL_ALWAYS_PASS) {
				glStencilTestEnabled = true;
				_setStencilTest(state.stencil.stencilTest, state.stencil.stencilReference);
			}
		}

		state.stencil.frontStencilFail = frontStencilFail;
		state.stencil.frontStencilZFail = frontZFail;
		state.stencil.frontStencilZPass = frontZPass;
		state.stencil.backStencilFail = backStencilFail;
		state.stencil.backStencilZFail = backZFail;
		state.stencil.backStencilZPass = backZPass;
	}
}

void G3DRenderDevice::setStencilOp(StencilOp fail, StencilOp zfail, StencilOp zpass)
{
	debugAssert(!inPrimitive);

	setStencilOp(fail, zfail, zpass, fail, zfail, zpass);
}

void G3DRenderDevice::setBlendFunc(BlendFunc src, BlendFunc dst, BlendEq eq)
{
	debugAssert(!inPrimitive);

	minStateChange();
	if (src == BLEND_CURRENT) {
		src = state.srcBlendFunc;
	}

	if (dst == BLEND_CURRENT) {
		dst = state.dstBlendFunc;
	}

	if (eq == BLENDEQ_CURRENT) {
		eq = state.blendEq;
	}

	if ((state.dstBlendFunc != dst) || (state.srcBlendFunc != src) || (state.blendEq != eq)) {
		minGLStateChange();

		state.dstBlendFunc = dst;
		state.srcBlendFunc = src;
		state.blendEq = eq;
	}
}

void G3DRenderDevice::setShadeMode(ShadeMode s)
{
	minStateChange();
	if (s != state.shadeMode) {
		state.shadeMode = s;
		minGLStateChange();
	}
}

void G3DRenderDevice::setCullFace(CullFace f)
{
	minStateChange();
	if (f != state.cullFace) {
		minGLStateChange();
		debugAssertM(f == CULL_FRONT || f == CULL_BACK || f == CULL_NONE, "Fell through switch");

		state.cullFace = f;
	}
}

void G3DRenderDevice::setPolygonOffset(double offset)
{
	debugAssert(!inPrimitive);

	minStateChange();

	if (state.polygonOffset != offset) {
		minGLStateChange();
		state.polygonOffset = offset;
	}
}

void G3DRenderDevice::setLineWidth(double width)
{
	debugAssert(!inPrimitive);
	minStateChange();
	if (state.lineWidth != width) {
		minGLStateChange();
		state.lineWidth = width;
	}
}

void G3DRenderDevice::setPointSize(double width)
{
	debugAssert(!inPrimitive);
	minStateChange();
	if (state.pointSize != width) {
		minGLStateChange();
		state.pointSize = width;
	}
}

void G3DRenderDevice::setSpecularCoefficient(const G3D::Color3& c)
{
	minStateChange();
	if (state.specular != c) {
		state.specular = c;
		glSpecular = c;
		minGLStateChange();
	}
}

void G3DRenderDevice::setSpecularCoefficient(float s)
{
	setSpecularCoefficient(s * G3D::Color3::white());
}

void G3DRenderDevice::setShininess(float s)
{
	minStateChange();
	if (state.shininess != s) {
		state.shininess = s;
		if (s >= 0.0f && s <= glMaxShininess) {
			glShininess = s;
		}
		minGLStateChange();
	}
}

void G3DRenderDevice::enableLighting()
{
	debugAssert(!inPrimitive);
	minStateChange();
	if (!state.lights.lighting) {
		minGLStateChange();
		state.lights.lighting = true;
		state.lights.changed = true;
		sceneValid = false;
	}
}

void G3DRenderDevice::disableLighting()
{
	debugAssert(!inPrimitive);
	minStateChange();
	if (state.lights.lighting) {
		minGLStateChange();
		state.lights.lighting = false;
		state.lights.changed = true;
		sceneValid = false;
	}
}

void G3DRenderDevice::setAmbientLightColor(const G3D::Color4& color)
{
	debugAssert(!inPrimitive);

	minStateChange();
	if (color != state.lights.ambient) {
		eyeAmbient = G3D::Color3(
			(float) (color.r / lightSaturation),
			(float) (color.g / lightSaturation),
			(float) (color.b / lightSaturation)
		);

		state.lights.changed = true;
		minGLStateChange();
		state.lights.ambient = color;
		sceneValid = false;
	}
}

void G3DRenderDevice::setAmbientLightColor(const G3D::Color3& color)
{
	setAmbientLightColor(G3D::Color4(color, 1.0));
}

void G3DRenderDevice::setLight(int i, const G3D::GLight& light)
{
	setLight(i, &light, false);
}

void G3DRenderDevice::setLight(int i, void* x)
{
	debugAssert(x == nullptr);
	(void) x;
	setLight(i, nullptr, false);
}

void G3DRenderDevice::setLight(int i, const G3D::GLight* _light, bool force)
{
	debugAssert(i >= 0);
	debugAssert(i < MAX_LIGHTS);

	minStateChange();

	if (_light == nullptr) {
		if (state.lights.lightEnabled[i] || force) {
			state.lights.lightEnabled[i] = false;
			state.lights.changed = true;
			sceneValid = false;
		}

		minGLStateChange();
	}
	else {
		const G3D::GLight& light = *_light;

		for (int j = 0; j < 3; ++j) {
			debugAssert(light.attenuation[j] >= 0);
		}

		if (!state.lights.lightEnabled[i] || force) {
			state.lights.lightEnabled[i] = true;
			state.lights.changed = true;
			sceneValid = false;
		}

		if ((state.lights.light[i] != light) || force) {
			state.lights.changed = true;
			state.lights.light[i] = light;

			minGLStateChange();

			G3D::Color3 brightness = light.color / lightSaturation;
			EyeLight& eye = eyeLight[i];

			eye.position = state.matrices.cameraToWorldMatrixInverse.toMatrix4() * light.position;
			eye.diffuse = light.diffuse ? brightness : G3D::Color3::black();
			eye.specular = light.specular ? brightness : G3D::Color3::black();
			eye.spotDirection = (state.matrices.cameraToWorldMatrixInverse.rotation * light.spotDirection).direction();
			eye.spotCutoff = light.spotCutoff == 180.0 ? -2.0f : (float) cos(G3D::toRadians(light.spotCutoff));
			eye.attenuation[0] = (float) light.attenuation[0];
			eye.attenuation[1] = (float) light.attenuation[1];
			eye.attenuation[2] = (float) light.attenuation[2];
			sceneValid = false;
		}
	}
}

void G3DRenderDevice::setNormal(const G3D::Vector3& normal)
{
	state.normal = normal;
	glNormal = normal;
	minStateChange();
	minGLStateChange();
}

void G3DRenderDevice::setTexCoord(uint32_t unit, const G3D::Vector4& texCoord)
{
	debugAssertM(unit < numTextureCoords(), "Texture coordinate unit out of range");
	state.textureUnit[unit].texCoord = texCoord;
	state.touchedTextureUnit(unit);
	minStateChange();
	minGLStateChange();
}

void G3DRenderDevice::setTexCoord(uint32_t unit, const G3D::Vector2& texCoord)
{
	setTexCoord(unit, G3D::Vector4(texCoord, 0, 1));
}

void G3DRenderDevice::setTexture(uint32_t unit, std::shared_ptr<G3DTexture> texture)
{
	bool fixedFunction = unit < numTextureUnits();

	debugAssertM(!inPrimitive, "Can't change textures while rendering a primitive.");
	debugAssertM(unit < numTextures(), "Texture unit out of range");

	G3DTexture* oldTexture = state.textureUnit[unit].texture.get();
	majStateChange();

	if (oldTexture == texture.get()) {
		return;
	}

	majGLStateChange();

	state.textureUnit[unit].texture = texture;
	state.touchedTextureUnit(unit);

	if (oldTexture == nullptr || texture == nullptr) {
		if (fixedFunction) {
			forceSetTextureMatrix(unit, state.textureUnit[unit].textureMatrix);
		}
	}
}

void G3DRenderDevice::forceSetTextureMatrix(int unit, const float* m)
{
	minStateChange();
	minGLStateChange();

	state.touchedTextureUnit(unit);
	std::memcpy(state.textureUnit[unit].textureMatrix, m, sizeof(float) * 16);

	if (unit == 1) {
		sceneValid = false;
	}
}

void G3DRenderDevice::setTextureMatrix(uint32_t unit, const float* m)
{
	debugAssert(!inPrimitive);
	debugAssertM(unit < numTextureUnits(), "Texture unit out of range");

	if (std::memcmp(m, state.textureUnit[unit].textureMatrix, sizeof(float) * 16)) {
		forceSetTextureMatrix(unit, m);
	}
}

void G3DRenderDevice::setTextureMatrix(uint32_t unit, const G3D::CoordinateFrame& c)
{
	float m[16] = {
		c.rotation[0][0],
		c.rotation[0][1],
		c.rotation[0][2],
		c.translation.x,
		c.rotation[1][0],
		c.rotation[1][1],
		c.rotation[1][2],
		c.translation.y,
		c.rotation[2][0],
		c.rotation[2][1],
		c.rotation[2][2],
		c.translation.z,
		0,
		0,
		0,
		1
	};

	setTextureMatrix(unit, m);
}

void G3DRenderDevice::setTextureLODBias(uint32_t unit, float bias)
{
	minStateChange();
	if (state.textureUnit[unit].LODBias != bias) {
		state.touchedTextureUnit(unit);

		state.textureUnit[unit].LODBias = bias;

		minGLStateChange();
	}
}

void G3DRenderDevice::setTextureCombineMode(uint32_t unit, CombineMode mode)
{
	minStateChange();
	if (mode == TEX_CURRENT) {
		return;
	}

	debugAssertM(unit < numTextureUnits(), "Texture unit out of range");
	debugAssertM(mode == TEX_MODULATE, "Unsupported texture combine mode");

	if ((state.textureUnit[unit].combineMode != mode)) {
		minGLStateChange();
		state.touchedTextureUnit(unit);

		state.textureUnit[unit].combineMode = mode;
	}
}

void G3DRenderDevice::resetTextureUnit(uint32_t unit)
{
	debugAssertM(unit < numTextureUnits(), "Texture unit out of range");

	RenderState newState(state);
	state.textureUnit[unit] = RenderState::TextureUnit();
	state.touchedTextureUnit(unit);
	setState(newState);
}

void G3DRenderDevice::configureReflectionMap(uint32_t textureUnit, std::shared_ptr<G3DTexture> reflectionTexture)
{
	G3D::CoordinateFrame cframe = getCameraToWorldMatrix();

	cframe.translation = G3D::Vector3::zero();

	setTexture(textureUnit, reflectionTexture);

	setTextureMatrix(textureUnit, cframe);

	minStateChange();
	minGLStateChange();
	reflectionMap[textureUnit] = true;
}

void G3DRenderDevice::setObjectToWorldMatrix(const G3D::CoordinateFrame& cFrame)
{
	minStateChange();
	debugAssert(!inPrimitive);

	state.matrices.changed = true;
	state.matrices.objectToWorldMatrix = cFrame;
	minGLStateChange();
}

void G3DRenderDevice::setCameraToWorldMatrix(const G3D::CoordinateFrame& cFrame)
{
	debugAssert(!inPrimitive);
	majStateChange();
	majGLStateChange();

	state.matrices.changed = true;
	state.matrices.cameraToWorldMatrix = cFrame;
	state.matrices.cameraToWorldMatrixInverse = cFrame.inverse();

	for (int i = 0; i < MAX_LIGHTS; ++i) {
		bool wasEnabled = state.lights.lightEnabled[i];
		setLight(i, &state.lights.light[i], true);
		if (!wasEnabled) {
			setLight(i, nullptr);
		}
	}
}

void G3DRenderDevice::setProjectionMatrix(const G3D::Matrix4& P)
{
	minStateChange();
	if (state.matrices.projectionMatrix != P) {
		state.matrices.projectionMatrix = P;
		state.matrices.changed = true;
		minGLStateChange();
	}
}

G3D::CoordinateFrame G3DRenderDevice::getModelViewMatrix() const
{
	return state.matrices.cameraToWorldMatrixInverse * getObjectToWorldMatrix();
}

void G3DRenderDevice::setProjectionAndCameraMatrix(const G3D::GCamera& camera)
{
	double pixelAspect = state.viewport.width() / state.viewport.height();

	double y = -camera.getNearPlaneZ() * tan(camera.getFieldOfView() / 2.0);
	double x = y * pixelAspect;

	double r, l, t, b, n, f;
	n = -camera.getNearPlaneZ();
	f = -camera.getFarPlaneZ();
	r = x;
	l = -x;
	t = y;
	b = -y;

	setProjectionMatrix(G3D::Matrix4::perspectiveProjection(l, r, b, t, n, f));
	setCameraToWorldMatrix(camera.getCoordinateFrame());
}

G3D::Vector4 G3DRenderDevice::project(const G3D::Vector3& v) const
{
	return project(G3D::Vector4(v, 1));
}

G3D::Vector4 G3DRenderDevice::project(const G3D::Vector4& v) const
{
	const G3D::Matrix4 modelView = getModelViewMatrix().toMatrix4();
	const G3D::Matrix4& projection = state.matrices.projectionMatrix;
	const double viewport[4] = {
		(double) (int) state.viewport.x0(),
		(double) (int) (height() - state.viewport.y1()),
		(double) (int) state.viewport.width(),
		(double) (int) state.viewport.height(),
	};

	G3D::Vector4 T[4];
	int r, c, i;
	for (r = 0; r < 4; ++r) {
		for (c = 0; c < 4; ++c) {
			T[r][c] = 0;
			for (i = 0; i < 4; ++i) {
				T[r][c] += (double) projection[r][i] * (double) modelView[i][c];
			}
		}
	}

	G3D::Vector4 result;
	for (r = 0; r < 4; ++r) {
		result[r] = T[r].dot(v);
	}

	const double rhw = 1 / result.w;

	return G3D::Vector4(
		(1 + result.x * rhw) * viewport[2] / 2 + viewport[0],
		(1 - result.y * rhw) * viewport[3] / 2 + viewport[1],
		(result.z * rhw) * (1.0 - 0.0) + 0.0,
		rhw
	);
}

void G3DRenderDevice::beginPrimitive(Primitive p)
{
	debugAssertM(!inPrimitive, "Already inside a primitive");

	inPrimitive = true;
	currentPrimitiveVertexCount = 0;
	currentPrimitive = p;
	primitiveVertices.clear();
}

void G3DRenderDevice::endPrimitive()
{
	endPrimitive({}, false);
}

void G3DRenderDevice::endPrimitive(const Gpu::Draw& draw, bool sampleDepth)
{
	debugAssertM(inPrimitive, "Call to endPrimitive() without matching beginPrimitive()");

	mDebugNumMinorStateChanges += currentPrimitiveVertexCount;
	mDebugNumMinorOpenGLStateChanges += currentPrimitiveVertexCount;
	countTriangles(currentPrimitive, currentPrimitiveVertexCount);

	inPrimitive = false;

	sendPrimitive(currentPrimitive, primitiveVertices, draw, sampleDepth);
	primitiveVertices.clear();
}

void G3DRenderDevice::sendVertex(const G3D::Vector2& vertex)
{
	sendVertex(G3D::Vector4(vertex, 0, 1));
}

void G3DRenderDevice::sendVertex(const G3D::Vector3& vertex)
{
	sendVertex(G3D::Vector4(vertex, 1));
}

void G3DRenderDevice::sendVertex(const G3D::Vector4& vertex)
{
	debugAssertM(inPrimitive, "Can only be called inside beginPrimitive()...endPrimitive()");
	primitiveVertices.push_back(this->vertex(vertex));
	++currentPrimitiveVertexCount;
}

void G3DRenderDevice::countTriangles(Primitive primitive, int numVertices)
{
	switch (primitive) {
	case LINES:
		triangleCount += (numVertices / 2);
		break;

	case LINE_STRIP:
		triangleCount += (numVertices - 1);
		break;

	case TRIANGLES:
		triangleCount += (numVertices / 3);
		break;

	case TRIANGLE_STRIP:
	case TRIANGLE_FAN:
		triangleCount += (numVertices - 2);
		break;

	case QUADS:
		triangleCount += ((numVertices / 4) * 2);
		break;

	case QUAD_STRIP:
		triangleCount += (((numVertices / 2) - 1) * 2);
		break;

	case POINTS:
		triangleCount += numVertices;
		break;
	}
}

void G3DRenderDevice::beginIndexedPrimitives()
{
	debugAssert(!inPrimitive);
	debugAssert(!inIndexedPrimitive);

	inIndexedPrimitive = true;
}

void G3DRenderDevice::endIndexedPrimitives()
{
	debugAssert(!inPrimitive);
	debugAssert(inIndexedPrimitive);

	inIndexedPrimitive = false;
	currentVARArea = nullptr;
	vertexArray = G3DVAR();
	normalArray = G3DVAR();
	texCoordArray = G3DVAR();
}

void G3DRenderDevice::setVARAreaFromVAR(const G3DVAR& v)
{
	debugAssert(inIndexedPrimitive);
	debugAssert(!inPrimitive);
	alwaysAssertM(
		currentVARArea.isNull() || (v.area == currentVARArea),
		"All vertex arrays used within a single begin/endIndexedPrimitive"
		" block must share the same VARArea."
	);

	majStateChange();

	if (v.area != currentVARArea) {
		currentVARArea = v.area;
		majGLStateChange();
	}
}

void G3DRenderDevice::setVertexArray(const G3DVAR& v)
{
	setVARAreaFromVAR(v);
	vertexArray = v;
}

void G3DRenderDevice::setNormalArray(const G3DVAR& v)
{
	setVARAreaFromVAR(v);
	normalArray = v;
}

void G3DRenderDevice::setTexCoordArray(unsigned int unit, const G3DVAR& v)
{
	setVARAreaFromVAR(v);
	debugAssertM(unit == 0, "Only texture coordinate array 0 is supported");
	texCoordArray = v;
}

void G3DRenderDevice::internalSendIndices(Primitive primitive, size_t indexSize, int numIndices, const void* index)
{
	debugAssert(inIndexedPrimitive);
	debugAssertM(vertexArray.valid(), "Vertex array is not valid");
	debugAssertM(indexSize == 2 || indexSize == 4, "Indices must be 16 or 32 bits each.");

	uint32_t count = triangulatedCount(primitive, (uint32_t) numIndices);

	if (count == 0) {
		return;
	}

	Gpu::Transient indices = device.allocate(Gpu::BufferUsage::Index, (uint32_t) (count * indexSize));

	if (indexSize == 4) {
		copyIndices<uint32_t>(primitive, (uint32_t) numIndices, index, indices.data);
	}
	else {
		copyIndices<uint16_t>(primitive, (uint32_t) numIndices, index, indices.data);
	}

	Gpu::PipelineDesc pipelineDesc = currentPipelineDesc();
	Gpu::Draw draw;
	const G3DVAR* arrays[3] = {&vertexArray, &normalArray, &texCoordArray};
	uint32_t streams = 1;

	if (normalArray.valid()) {
		debugAssertM(texCoordArray.valid(), "Normal arrays require a texture coordinate array");
		pipelineDesc.vertex = litVertex;
		streams = 3;
	}
	else {
		pipelineDesc.vertex = volumeVertex;
	}

	pipelineDesc.fragment = fragmentShader();

	for (uint32_t s = 0; s < streams; s++) {
		pipelineDesc.layout.attributes[s] = {(uint8_t) s, (uint8_t) s, arrays[s]->underlyingRepresentation, 0};
		pipelineDesc.layout.streams[s] = {(uint16_t) arrays[s]->elementSize, false};
		draw.vertexBuffers[s] = arrayBuffer(*arrays[s], draw.vertexOffsets[s]);
	}

	pipelineDesc.layout.attributeCount = streams;
	pipelineDesc.layout.streamCount = streams;

	draw.pipeline = pipeline(pipelineDesc);
	draw.indexBuffer = indices.buffer;
	draw.indexOffset = indices.offset;
	draw.indexFormat = indexSize == 4 ? Gpu::IndexFormat::Uint32 : Gpu::IndexFormat::Uint16;
	draw.count = count;
	draw.sharedBlock = sceneBlock();
	draw.drawBlock = objectBlock();
	draw.textures[0] = textureBinding(0);
	draw.textures[1] = textureBinding(1);
	draw.stencilReference = (uint32_t) glStencilReference;

	submit(draw, false);
}

Gpu::VertexLayout G3DRenderDevice::immediateLayout()
{
	Gpu::VertexLayout layout;
	layout.attributes[0] = {0, 0, Gpu::AttributeFormat::Float4, offsetof(Vertex, position)};
	layout.attributes[1] = {1, 0, Gpu::AttributeFormat::Float3, offsetof(Vertex, normal)};
	layout.attributes[2] = {2, 0, Gpu::AttributeFormat::Float4, offsetof(Vertex, color)};
	layout.attributes[3] = {3, 0, Gpu::AttributeFormat::Float2, offsetof(Vertex, texCoord)};
	layout.attributeCount = 4;
	layout.streams[0] = {sizeof(Vertex), false};
	layout.streamCount = 1;
	return layout;
}

G3D::Vector2 G3DRenderDevice::transformTexCoord(const G3D::Vector4& texCoord) const
{
	const float* matrix = state.textureUnit[0].textureMatrix;
	float s = matrix[0] * texCoord.x + matrix[1] * texCoord.y + matrix[2] * texCoord.z + matrix[3] * texCoord.w;
	float t = matrix[4] * texCoord.x + matrix[5] * texCoord.y + matrix[6] * texCoord.z + matrix[7] * texCoord.w;
	float q = matrix[12] * texCoord.x + matrix[13] * texCoord.y + matrix[14] * texCoord.z + matrix[15] * texCoord.w;

	return G3D::Vector2(s / q, t / q);
}

G3DRenderDevice::Vertex G3DRenderDevice::vertex(const G3D::Vector4& position) const
{
	return {position, glNormal, state.color, transformTexCoord(state.textureUnit[0].texCoord)};
}

void G3DRenderDevice::sendPrimitive(
	Primitive primitive, std::span<const Vertex> vertices, Gpu::Draw draw, bool sampleDepth
)
{
	if (primitive == LINES || primitive == LINE_STRIP) {
		debugAssert(!draw.pipeline);
		sendLines(primitive, vertices);
		return;
	}

	uint32_t count = triangulatedCount(primitive, (uint32_t) vertices.size());

	if (count == 0) {
		return;
	}

	Gpu::Transient transient = device.allocate(Gpu::BufferUsage::Vertex, (uint32_t) (count * sizeof(Vertex)));
	Vertex* target = reinterpret_cast<Vertex*>(transient.data);

	triangulate(primitive, (uint32_t) vertices.size(), [&](uint32_t i) { *target++ = vertices[i]; });

	if (!draw.pipeline) {
		Gpu::PipelineDesc pipelineDesc = currentPipelineDesc();
		pipelineDesc.vertex = immediateVertex;
		pipelineDesc.fragment = fragmentShader();
		pipelineDesc.layout = immediateLayout();
		draw.pipeline = pipeline(pipelineDesc);
	}

	if (!draw.sharedBlock.buffer) {
		draw.sharedBlock = sceneBlock();
	}

	if (!draw.textures[0].texture) {
		draw.textures[0] = textureBinding(0);
	}

	if (!draw.textures[1].texture) {
		draw.textures[1] = textureBinding(1);
	}

	draw.vertexBuffers[0] = transient.buffer;
	draw.vertexOffsets[0] = transient.offset;
	draw.count = count;
	draw.drawBlock = objectBlock();
	draw.stencilReference = (uint32_t) glStencilReference;

	submit(draw, sampleDepth);
}

void G3DRenderDevice::sendLines(Primitive primitive, std::span<const Vertex> vertices)
{
	size_t count = vertices.size();
	size_t segments = primitive == LINES ? count / 2 : (count > 0 ? count - 1 : 0);

	if (segments == 0) {
		return;
	}

	Gpu::Transient transient = device.allocate(Gpu::BufferUsage::Vertex, (uint32_t) (segments * 2 * sizeof(Vertex)));
	Vertex* target = reinterpret_cast<Vertex*>(transient.data);

	if (primitive == LINES) {
		std::memcpy(target, vertices.data(), segments * 2 * sizeof(Vertex));
	}
	else {
		for (size_t i = 0; i < segments; i++) {
			*target++ = vertices[i];
			*target++ = vertices[i + 1];
		}
	}

	Gpu::PipelineDesc pipelineDesc = currentPipelineDesc();
	pipelineDesc.vertex = lineVertex;
	pipelineDesc.fragment = lineFragment;
	pipelineDesc.cull = Gpu::Cull::None;
	pipelineDesc.depth.bias = 0.0f;
	pipelineDesc.depth.slopeBias = 0.0f;

	const Gpu::VertexLayout vertexLayout = immediateLayout();

	const uint32_t endpointAttributes = vertexLayout.attributeCount;
	for (uint32_t location = 0; location < 2 * endpointAttributes; location++) {
		const Gpu::VertexAttribute& attribute = vertexLayout.attributes[location % endpointAttributes];
		uint16_t offset = (uint16_t) (attribute.offset + (location < endpointAttributes ? 0 : sizeof(Vertex)));

		pipelineDesc.layout.attributes[location] = {(uint8_t) location, 0, attribute.format, offset};
	}

	pipelineDesc.layout.attributeCount = 2 * endpointAttributes;
	pipelineDesc.layout.streams[0] = {(uint16_t) (2 * sizeof(Vertex)), true};
	pipelineDesc.layout.streamCount = 1;

	Gpu::Draw draw;
	draw.pipeline = pipeline(pipelineDesc);
	draw.vertexBuffers[0] = transient.buffer;
	draw.vertexOffsets[0] = transient.offset;
	draw.count = lineCornerCount;
	draw.instances = (uint32_t) segments;
	draw.sharedBlock = sceneBlock();
	draw.drawBlock = objectBlock();
	draw.textures[0] = textureBinding(0);
	draw.stencilReference = (uint32_t) glStencilReference;

	submit(draw, false);
}

void G3DRenderDevice::submit(const Gpu::Draw& draw, bool sampleDepth)
{
	if (sampleDepth != passSampleDepth) {
		if (!draws.empty() || passPending) {
			flush();
		}

		passSampleDepth = sampleDepth;
	}

	draws.push_back(draw);
}

void G3DRenderDevice::flush()
{
	if (draws.empty() && !passPending) {
		return;
	}

	pass.target = _window.target;
	pass.sampleDepth = passSampleDepth;
	pass.draws = draws;
	device.render(pass);

	draws.clear();
	passTextures.clear();
	pass.clearColor = false;
	pass.clearDepth = false;
	pass.clearStencil = false;
	pass.draws = {};
	passPending = false;
}

Gpu::PipelineDesc G3DRenderDevice::currentPipelineDesc() const
{
	Gpu::PipelineDesc pipelineDesc;
	pipelineDesc.samples = _window.samples;
	pipelineDesc.cull = toCull(state.cullFace);

	if (!((state.dstBlendFunc == BLEND_ZERO) && (state.srcBlendFunc == BLEND_ONE) &&
		  ((state.blendEq == BLENDEQ_ADD) || (state.blendEq == BLENDEQ_SUBTRACT)))) {
		debugAssertM(state.blendEq == BLENDEQ_ADD, "Unsupported blend equation");
		pipelineDesc.blend = {true, toBlendFactor(state.srcBlendFunc), toBlendFactor(state.dstBlendFunc)};
	}

	pipelineDesc.depth.compare = toCompare(state.depthTest);
	pipelineDesc.depth.write = state.depthWrite && state.depthTest != DEPTH_ALWAYS_PASS;

	if (state.polygonOffset != 0) {
		pipelineDesc.depth.bias = (float) G3D::sign(state.polygonOffset);
		pipelineDesc.depth.slopeBias = (float) state.polygonOffset;
	}

	if (glStencilTestEnabled) {
		pipelineDesc.stencil.enabled = true;
		pipelineDesc.stencil.compare = toCompare(glStencilFunction);
		pipelineDesc.stencil.front = {
			toStencilOperation(state.stencil.frontStencilFail),
			toStencilOperation(state.stencil.frontStencilZFail),
			toStencilOperation(state.stencil.frontStencilZPass)
		};
		pipelineDesc.stencil.back = {
			toStencilOperation(state.stencil.backStencilFail),
			toStencilOperation(state.stencil.backStencilZFail),
			toStencilOperation(state.stencil.backStencilZPass)
		};
	}

	pipelineDesc.colorMask = {state.colorWrite, state.colorWrite, state.colorWrite, state.alphaWrite};
	return pipelineDesc;
}

Gpu::Shader G3DRenderDevice::fragmentShader() const
{
	return state.textureUnit[1].texture && reflectionMap[1] ? reflectFragment : modulateFragment;
}

Gpu::Pipeline G3DRenderDevice::pipeline(const Gpu::PipelineDesc& pipelineDesc)
{
	if (!lastPipeline || pipelineDesc != lastPipelineDesc) {
		lastPipelineDesc = pipelineDesc;
		lastPipeline = device.pipeline(pipelineDesc);
	}

	return lastPipeline;
}

Gpu::UniformBinding G3DRenderDevice::sceneBlock()
{
	if (sceneValid) {
		return lastScene;
	}

	SceneBlock block = {};
	const float* rotation = state.textureUnit[1].textureMatrix;

	block.ambient[0] = eyeAmbient.r;
	block.ambient[1] = eyeAmbient.g;
	block.ambient[2] = eyeAmbient.b;
	block.ambient[3] = 1.0f;
	block.lighting = state.lights.lighting;

	for (int r = 0; r < 3; r++) {
		for (int c = 0; c < 3; c++) {
			block.cameraRotation[r * 4 + c] = rotation[r * 4 + c];
		}
	}

	block.cameraRotation[15] = 1.0f;

	for (int i = 0; i < MAX_LIGHTS; i++) {
		if (!state.lights.lightEnabled[i]) {
			continue;
		}

		const EyeLight& light = eyeLight[i];
		LightBlock& out = block.lights[block.lightCount++];

		out.position[0] = light.position.x;
		out.position[1] = light.position.y;
		out.position[2] = light.position.z;
		out.position[3] = light.position.w;
		out.diffuse[0] = light.diffuse.r;
		out.diffuse[1] = light.diffuse.g;
		out.diffuse[2] = light.diffuse.b;
		out.specular[0] = light.specular.r;
		out.specular[1] = light.specular.g;
		out.specular[2] = light.specular.b;
		out.spot[0] = light.spotDirection.x;
		out.spot[1] = light.spotDirection.y;
		out.spot[2] = light.spotDirection.z;
		out.spot[3] = light.spotCutoff;
		out.attenuation[0] = light.attenuation[0];
		out.attenuation[1] = light.attenuation[1];
		out.attenuation[2] = light.attenuation[2];
	}

	Gpu::Transient transient = device.allocate(Gpu::BufferUsage::Uniform, sizeof(block));
	std::memcpy(transient.data, &block, sizeof(block));

	lastScene = {transient.buffer, transient.offset};
	sceneValid = true;
	return lastScene;
}

Gpu::UniformBinding G3DRenderDevice::objectBlock()
{
	G3D::Matrix4 modelView = getModelViewMatrix().toMatrix4();
	G3D::Matrix4 modelViewProjection = clipSpace(state.matrices.projectionMatrix) * modelView;
	G3D::Vector2 texCoord = transformTexCoord(state.textureUnit[0].texCoord);
	ObjectBlock block;

	std::memcpy(block.modelViewProjection, modelViewProjection[0], sizeof(block.modelViewProjection));
	std::memcpy(block.modelView, modelView[0], sizeof(block.modelView));
	block.color[0] = state.color.r;
	block.color[1] = state.color.g;
	block.color[2] = state.color.b;
	block.color[3] = state.color.a;
	block.normal[0] = glNormal.x;
	block.normal[1] = glNormal.y;
	block.normal[2] = glNormal.z;
	block.normal[3] = 0.0f;
	block.texCoord[0] = texCoord.x;
	block.texCoord[1] = texCoord.y;
	block.texCoord[2] = 0.0f;
	block.texCoord[3] = 0.0f;
	block.specular[0] = glSpecular.r;
	block.specular[1] = glSpecular.g;
	block.specular[2] = glSpecular.b;
	block.shininess = glShininess;
	block.alphaFunction = (uint32_t) toCompare(state.alphaTest);
	block.alphaReference = (float) state.alphaReference;
	block.viewport[0] = (float) _window.width;
	block.viewport[1] = (float) _window.height;
	block.lineWidth = (float) state.lineWidth;
	block.multisample = _window.samples > 1;

	Gpu::Transient transient = device.allocate(Gpu::BufferUsage::Uniform, sizeof(block));
	std::memcpy(transient.data, &block, sizeof(block));

	return {transient.buffer, transient.offset};
}

Gpu::TextureBinding G3DRenderDevice::textureBinding(uint32_t unit)
{
	const std::shared_ptr<G3DTexture>& texture = state.textureUnit[unit].texture;

	if (!texture) {
		return {};
	}

	if (passTextures.empty() || passTextures.back() != texture) {
		passTextures.push_back(texture);
	}

	return texture->binding();
}

Gpu::Buffer G3DRenderDevice::arrayBuffer(const G3DVAR& v, uint32_t& offset)
{
	Gpu::Buffer buffer = v.area->bind(device, frameSerial, offset);
	offset += (uint32_t) v._pointer;
	return buffer;
}

} // namespace RBX::Render
