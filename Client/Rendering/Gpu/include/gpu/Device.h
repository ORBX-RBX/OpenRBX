#ifndef GPU_DEVICE_H
#define GPU_DEVICE_H

#include <compare>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <string>

namespace RBX::Gpu {

template <typename Tag>
struct Handle
{
	uint32_t index = 0;

	explicit operator bool() const { return index != 0; }
	auto operator<=>(const Handle&) const = default;
};

using Buffer = Handle<struct BufferTag>;
using Texture = Handle<struct TextureTag>;
using Shader = Handle<struct ShaderTag>;
using Pipeline = Handle<struct PipelineTag>;
using Target = Handle<struct TargetTag>;
using Swapchain = Handle<struct SwapchainTag>;

constexpr uint32_t sharedBlockSize = 1024;
constexpr uint32_t drawBlockSize = 512;
constexpr uint32_t maxTextures = 2;
constexpr uint32_t maxAttributes = 8;
constexpr uint32_t maxStreams = 6;

using Driver = void (*)();

enum class Format : uint8_t
{
	Rgb8,
	Rgba8,
	Luminance8,
	Alpha8,
};

enum class Filter : uint8_t
{
	Nearest,
	Linear,
};

enum class MipFilter : uint8_t
{
	None,
	Nearest,
	Linear,
};

enum class Address : uint8_t
{
	Repeat,
	Mirror,
	Clamp,
	Border,
};

enum class Border : uint8_t
{
	Transparent,
	OpaqueBlack,
	OpaqueWhite,
};

enum class Compare : uint8_t
{
	Never,
	Less,
	Equal,
	LessEqual,
	Greater,
	NotEqual,
	GreaterEqual,
	Always,
};

enum class BlendFactor : uint8_t
{
	Zero,
	One,
	SourceAlpha,
	InverseSourceAlpha,
	SourceColor,
	InverseSourceColor,
	DestinationColor,
	InverseDestinationColor,
	DestinationAlpha,
	InverseDestinationAlpha,
};

enum class StencilOperation : uint8_t
{
	Keep,
	IncrementWrap,
	DecrementWrap,
	Zero,
	Replace,
	IncrementClamp,
	DecrementClamp,
	Invert,
};

enum class Cull : uint8_t
{
	None,
	Back,
	Front,
};

enum class Topology : uint8_t
{
	TriangleList,
	TriangleStrip,
	LineList,
	LineStrip,
	PointList,
};

enum class AttributeFormat : uint8_t
{
	Float1,
	Float2,
	Float3,
	Float4,
	Unorm8x4,
};

enum class IndexFormat : uint8_t
{
	Uint16,
	Uint32,
};

enum class BufferUsage : uint8_t
{
	Vertex,
	Index,
	Uniform,
};

struct Adapter
{
	std::string vendor;
	std::string renderer;
	std::string version;
	std::string driverVersion;
	uint64_t videoMemory = 0;
};

struct DeviceDesc
{
	Driver driver = nullptr;
	std::span<const char* const> presentationExtensions;
};

struct TextureDesc
{
	uint32_t width = 0;
	uint32_t height = 0;
	uint32_t levels = 1;
	bool cube = false;
	Format format = Format::Rgba8;
};

struct SamplerDesc
{
	Filter minify = Filter::Linear;
	Filter magnify = Filter::Linear;
	MipFilter mip = MipFilter::None;
	Address addressU = Address::Repeat;
	Address addressV = Address::Repeat;
	Border border = Border::Transparent;
	float anisotropy = 1.0f;
	float lodBias = 0.0f;

	bool operator==(const SamplerDesc&) const = default;
};

struct TargetDesc
{
	uint32_t width = 0;
	uint32_t height = 0;
	uint32_t samples = 1;
};

struct VertexAttribute
{
	uint8_t location = 0;
	uint8_t stream = 0;
	AttributeFormat format = AttributeFormat::Float3;
	uint16_t offset = 0;

	auto operator<=>(const VertexAttribute&) const = default;
};

struct VertexStream
{
	uint16_t stride = 0;
	bool instanced = false;

	auto operator<=>(const VertexStream&) const = default;
};

struct VertexLayout
{
	VertexAttribute attributes[maxAttributes];
	uint32_t attributeCount = 0;
	VertexStream streams[maxStreams];
	uint32_t streamCount = 0;

	auto operator<=>(const VertexLayout&) const = default;
};

struct BlendState
{
	bool enabled = false;
	BlendFactor source = BlendFactor::One;
	BlendFactor destination = BlendFactor::Zero;

	auto operator<=>(const BlendState&) const = default;
};

struct DepthState
{
	Compare compare = Compare::LessEqual;
	bool write = true;
	float bias = 0.0f;
	float slopeBias = 0.0f;

	auto operator<=>(const DepthState&) const = default;
};

struct StencilFace
{
	StencilOperation fail = StencilOperation::Keep;
	StencilOperation depthFail = StencilOperation::Keep;
	StencilOperation pass = StencilOperation::Keep;

	auto operator<=>(const StencilFace&) const = default;
};

struct StencilState
{
	bool enabled = false;
	Compare compare = Compare::Always;
	StencilFace front;
	StencilFace back;

	auto operator<=>(const StencilState&) const = default;
};

struct ColorMask
{
	bool red = true;
	bool green = true;
	bool blue = true;
	bool alpha = true;

	auto operator<=>(const ColorMask&) const = default;
};

struct PipelineDesc
{
	Shader vertex;
	Shader fragment;
	uint32_t samples = 1;
	Topology topology = Topology::TriangleList;
	VertexLayout layout;
	Cull cull = Cull::Back;
	BlendState blend;
	DepthState depth;
	StencilState stencil;
	ColorMask colorMask;

	auto operator<=>(const PipelineDesc&) const = default;
};

struct Rect
{
	int32_t x = 0;
	int32_t y = 0;
	uint32_t width = 0;
	uint32_t height = 0;

	bool operator==(const Rect&) const = default;
};

struct Overlay
{
	Target target;
	int32_t x = 0;
	int32_t y = 0;
};

struct Transient
{
	Buffer buffer;
	uint32_t offset = 0;
	std::byte* data = nullptr;
};

struct UniformBinding
{
	Buffer buffer;
	uint32_t offset = 0;
};

struct TextureBinding
{
	Texture texture;
	SamplerDesc sampler;

	bool operator==(const TextureBinding&) const = default;
};

struct Draw
{
	Pipeline pipeline;
	Buffer vertexBuffers[maxStreams];
	uint32_t vertexOffsets[maxStreams] = {};
	Buffer indexBuffer;
	uint32_t indexOffset = 0;
	IndexFormat indexFormat = IndexFormat::Uint16;
	uint32_t count = 0;
	uint32_t instances = 1;
	UniformBinding sharedBlock;
	UniformBinding drawBlock;
	TextureBinding textures[maxTextures];
	uint32_t stencilReference = 0;
	Rect scissor;
};

struct Pass
{
	Target target;
	bool clearColor = true;
	bool clearDepth = true;
	bool clearStencil = true;
	bool sampleDepth = false;
	float color[4] = {};
	float depth = 1.0f;
	uint32_t stencil = 0;
	std::span<const Draw> draws;
};

class Device
{
public:
	virtual ~Device() = default;

	virtual const Adapter& adapter() const = 0;
	virtual uint32_t sampleCounts() const = 0;
	virtual uint32_t depthBits() const = 0;
	virtual uint32_t maxTextureSize() const = 0;
	virtual void* presentationInstance() const = 0;

	virtual Buffer createBuffer(BufferUsage usage, std::span<const std::byte> data) = 0;
	virtual Texture createTexture(const TextureDesc& textureDesc, std::span<const std::byte> pixels) = 0;
	virtual Texture createAlphaTexture(Texture texture) = 0;
	virtual Shader shader(std::span<const uint32_t> code) = 0;
	virtual Target createTarget(const TargetDesc& targetDesc) = 0;
	virtual Texture depthTexture(Target target) = 0;
	virtual Pipeline pipeline(const PipelineDesc& pipelineDesc) = 0;
	virtual Swapchain createSwapchain(uint64_t surface) = 0;

	virtual void destroy(Buffer buffer) = 0;
	virtual void destroy(Texture texture) = 0;
	virtual void destroy(Target target) = 0;
	virtual void destroy(Swapchain swapchain) = 0;

	virtual void beginFrame() = 0;
	virtual Transient allocate(BufferUsage usage, uint32_t size) = 0;
	virtual void render(const Pass& pass) = 0;
	virtual void endFrame() = 0;

	virtual void read(Target target, std::span<std::byte> pixels) = 0;
	virtual void setOverlays(Swapchain swapchain, std::span<const Overlay> overlays) = 0;
	virtual void present(Swapchain swapchain, Target target) = 0;
};

std::unique_ptr<Device> createDevice(const DeviceDesc& deviceDesc);

} // namespace RBX::Gpu

#endif // GPU_DEVICE_H
