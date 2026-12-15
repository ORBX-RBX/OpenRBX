#ifndef GPU_WEBGPU_WEBGPUDEVICE_H
#define GPU_WEBGPU_WEBGPUDEVICE_H

#include "Common.h"

#include <array>
#include <map>
#include <memory>
#include <optional>
#include <string_view>
#include <unordered_map>
#include <vector>
#include <webgpu/webgpu.h>

namespace RBX::Gpu {

enum class TextureKind : uint8_t
{
	Filtered,
	Cube,
	Unfiltered,
	Multisampled,
};

constexpr size_t textureKindCount = static_cast<size_t>(TextureKind::Multisampled) + 1;
constexpr size_t indexFormatCount = static_cast<size_t>(IndexFormat::Uint32) + 1;

using TextureKinds = std::array<TextureKind, maxTextures>;

struct BufferData
{
	WGPUBuffer buffer = nullptr;
	std::unique_ptr<std::byte[]> mapped;
	bool uniform = false;
};

struct TextureData
{
	WGPUTexture texture = nullptr;
	WGPUTextureView view = nullptr;
	uint32_t width = 0;
	uint32_t height = 0;
	uint32_t levels = 1;
	bool cube = false;
	bool multisampled = false;
	bool depth = false;
};

struct TargetData
{
	TargetDesc targetDesc;
	WGPUTexture color = nullptr;
	WGPUTexture multisample = nullptr;
	WGPUTexture depth = nullptr;
	WGPUTextureView colorView = nullptr;
	WGPUTextureView multisampleView = nullptr;
	WGPUTextureView depthView = nullptr;
	Texture depthTexture;
};

struct SwapchainData
{
	WGPUSurface surface = nullptr;
	WGPUTextureFormat format = WGPUTextureFormat_Undefined;
	std::vector<Overlay> overlays;
};

struct ShaderData
{
	WGPUShaderModule module = nullptr;
	std::optional<TextureKind> textures[maxTextures];
};

struct LayoutData
{
	WGPUBindGroupLayout textures = nullptr;
	WGPUPipelineLayout pipeline = nullptr;
};

struct PipelineData
{
	PipelineDesc pipelineDesc;
	TextureKinds kinds;
	const LayoutData* layout = nullptr;
	WGPURenderPipeline variants[indexFormatCount] = {};
};

struct CopyData
{
	WGPURenderPipeline pipeline = nullptr;
	WGPUBindGroupLayout layout = nullptr;
};

struct Retired
{
	WGPUBuffer buffer = nullptr;
	WGPUTexture texture = nullptr;
};

struct TextureKey
{
	WGPUBindGroupLayout layout;
	uint32_t textures[maxTextures];
	WGPUSampler samplers[maxTextures];

	bool operator==(const TextureKey&) const = default;
};

struct TextureKeyHash
{
	size_t operator()(const TextureKey& key) const;
};

class WebGpuDevice : public Device
{
public:
	WebGpuDevice();
	~WebGpuDevice() override;

	const Adapter& adapter() const override { return description; }
	uint32_t sampleCounts() const override { return supportedSampleCounts; }
	uint32_t depthBits() const override { return 24; }
	uint32_t maxTextureSize() const override { return maxTextureDimension2D; }
	void* presentationInstance() const override;

	Buffer createBuffer(BufferUsage usage, std::span<const std::byte> data) override;
	Texture createTexture(const TextureDesc& textureDesc, std::span<const std::byte> pixels) override;
	Texture createAlphaTexture(Texture texture) override;
	Shader shader(std::span<const uint32_t> code) override;
	Target createTarget(const TargetDesc& targetDesc) override;
	Texture depthTexture(Target target) override;
	Pipeline pipeline(const PipelineDesc& pipelineDesc) override;
	Swapchain createSwapchain(uint64_t surface) override;

	void destroy(Buffer buffer) override;
	void destroy(Texture texture) override;
	void destroy(Target target) override;
	void destroy(Swapchain swapchain) override;

	void beginFrame() override;
	Transient allocate(BufferUsage usage, uint32_t size) override;
	void render(const Pass& pass) override;
	void endFrame() override;

	void read(Target target, std::span<std::byte> pixels) override;
	void setOverlays(Swapchain swapchain, std::span<const Overlay> overlays) override;
	void present(Swapchain swapchain, Target target) override;

private:
	void check();
	void createLayouts();

	WGPUBuffer allocateBuffer(uint64_t size, WGPUBufferUsage usage, std::span<const std::byte> data);
	TextureData allocateTexture(
		const WGPUTextureDescriptor& textureInfo, WGPUTextureViewDimension dimension, WGPUTextureAspect aspect
	);
	WGPUShaderModule compile(std::string_view code);
	CopyData createCopy(WGPUTextureFormat format, std::string_view entry);
	void submit(WGPUCommandEncoder commands);
	void resolve(WGPUCommandEncoder commands, const TargetData& target);
	void release(const Retired& retired);
	void retire(const Retired& retired);

	const LayoutData& layout(const TextureKinds& kinds);
	WGPURenderPipeline renderPipeline(PipelineData& data, IndexFormat format);
	WGPUSampler sampler(const SamplerDesc& samplerDesc);
	WGPUBindGroup uniformGroup(Buffer shared, Buffer draw);
	WGPUBindGroup textureGroup(const PipelineData& data, const TextureBinding* bindings);

	WGPUDevice device = nullptr;
	WGPUQueue queue = nullptr;
	Adapter description;
	uint32_t uniformAlignment = 0;
	uint32_t maxTextureDimension2D = 0;
	uint32_t supportedSampleCounts = 0;

	WGPUBindGroupLayout uniformLayout = nullptr;
	std::map<TextureKinds, LayoutData> layouts;
	std::unordered_map<uint64_t, WGPUBindGroup> uniformGroups;
	std::unordered_map<TextureKey, WGPUBindGroup, TextureKeyHash> textureGroups;
	std::unordered_map<SamplerDesc, WGPUSampler, SamplerHash> samplers;

	WGPUShaderModule copyModule = nullptr;
	CopyData alphaCopy;
	std::map<WGPUTextureFormat, CopyData> blits;
	WGPUBuffer blitRegions = nullptr;
	uint32_t blitCapacity = 0;

	Table<BufferData> buffers;
	Table<TextureData> textures;
	Table<TargetData> targets;
	Table<SwapchainData> swapchains;
	std::vector<ShaderData> shaders;
	std::map<std::vector<uint32_t>, Shader> shaderCache;
	std::vector<PipelineData> pipelines;
	std::map<PipelineDesc, Pipeline> pipelineCache;

	Buffer fallbackUniform;
	Texture fallbackTextures[textureKindCount];

	WGPUCommandEncoder frame = nullptr;
	std::vector<Chunk> chunks[bufferUsageCount];
	std::vector<Retired> retired;
};

} // namespace RBX::Gpu

#endif // GPU_WEBGPU_WEBGPUDEVICE_H
