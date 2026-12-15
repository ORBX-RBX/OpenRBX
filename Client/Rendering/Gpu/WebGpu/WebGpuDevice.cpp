#include "WebGpuDevice.h"

#include "gpu/WebGpu.h"

#include <algorithm>
#include <bit>
#include <charconv>
#include <cmath>
#include <cstring>
#include <ranges>
#include <stdexcept>
#include <string>
#include <utility>

namespace RBX::Gpu {

namespace {

constexpr WGPUTextureFormat colorFormat = WGPUTextureFormat_RGBA8Unorm;
constexpr WGPUTextureFormat depthFormat = WGPUTextureFormat_Depth24PlusStencil8;
constexpr uint32_t colorTexelSize = 4;
constexpr uint32_t multisampleCount = 4;
constexpr float maxSamplerAnisotropy = 16.0f;
constexpr uint32_t bufferAlignment = 4;
constexpr uint32_t cubeFaces = 6;
constexpr WGPUShaderStage stages = WGPUShaderStage_Vertex | WGPUShaderStage_Fragment;

constexpr std::string_view copyCode = R"(
struct Region
{
	offset : vec2<i32>,
	size : vec2<u32>,
}

@group(0) @binding(0) var source : texture_2d<f32>;
@group(0) @binding(1) var<uniform> region : Region;

@vertex
fn vertex(@builtin(vertex_index) index : u32) -> @builtin(position) vec4<f32>
{
	return vec4<f32>(f32(index & 1u) * 4.0 - 1.0, f32(index >> 1u) * 4.0 - 1.0, 0.0, 1.0);
}

@fragment
fn fragmentBlit(@builtin(position) position : vec4<f32>) -> @location(0) vec4<f32>
{
	let pixel = vec2<u32>(vec2<i32>(position.xy) - region.offset);
	return textureLoad(source, (pixel * 2u + 1u) * textureDimensions(source) / (region.size * 2u), 0);
}

@fragment
fn fragmentAlpha(@builtin(position) position : vec4<f32>) -> @location(0) vec4<f32>
{
	return vec4<f32>(1.0, 1.0, 1.0, textureLoad(source, vec2<u32>(position.xy), 0).a);
}
)";

struct Region
{
	int32_t x;
	int32_t y;
	uint32_t width;
	uint32_t height;
};

struct Connection
{
	WGPUInstance instance = nullptr;
	WGPUAdapter adapter = nullptr;
	WGPUDevice device = nullptr;
	std::string failure;
	void (*completed)() = nullptr;
};

Connection connection;

WGPUStringView toView(std::string_view text)
{
	return {text.data(), text.size()};
}

std::string toString(WGPUStringView view)
{
	if (!view.data) {
		return {};
	}
	return view.length == WGPU_STRLEN ? std::string(view.data) : std::string(view.data, view.length);
}

void fail(WGPUStringView message, const char* fallback)
{
	if (connection.failure.empty()) {
		connection.failure = toString(message);
		if (connection.failure.empty()) {
			connection.failure = fallback;
		}
	}
}

void deviceFailed(const WGPUDevice*, WGPUErrorType, WGPUStringView message, void*, void*)
{
	fail(message, "WebGPU device error");
}

void deviceLost(const WGPUDevice*, WGPUDeviceLostReason reason, WGPUStringView message, void*, void*)
{
	if (reason == WGPUDeviceLostReason_Unknown) {
		fail(message, "WebGPU device lost");
	}
}

void deviceReceived(WGPURequestDeviceStatus status, WGPUDevice device, WGPUStringView message, void*, void*)
{
	if (status == WGPURequestDeviceStatus_Success) {
		connection.device = device;
	}
	else {
		fail(message, "No WebGPU device");
	}
	connection.completed();
}

void adapterReceived(WGPURequestAdapterStatus status, WGPUAdapter adapter, WGPUStringView message, void*, void*)
{
	if (status != WGPURequestAdapterStatus_Success) {
		fail(message, "No WebGPU adapter");
		connection.completed();
		return;
	}
	connection.adapter = adapter;

	WGPULimits limits = WGPU_LIMITS_INIT;
	wgpuAdapterGetLimits(adapter, &limits);
	WGPUDeviceDescriptor deviceInfo = WGPU_DEVICE_DESCRIPTOR_INIT;
	deviceInfo.requiredLimits = &limits;
	deviceInfo.deviceLostCallbackInfo.mode = WGPUCallbackMode_AllowSpontaneous;
	deviceInfo.deviceLostCallbackInfo.callback = deviceLost;
	deviceInfo.uncapturedErrorCallbackInfo.callback = deviceFailed;
	WGPURequestDeviceCallbackInfo callbackInfo = WGPU_REQUEST_DEVICE_CALLBACK_INFO_INIT;
	callbackInfo.mode = WGPUCallbackMode_AllowSpontaneous;
	callbackInfo.callback = deviceReceived;
	wgpuAdapterRequestDevice(adapter, &deviceInfo, callbackInfo);
}

uint32_t texelSize(Format format)
{
	return format == Format::Rgb8 || format == Format::Rgba8 ? colorTexelSize : 1;
}

void convert(Format format, std::span<const std::byte> source, std::byte* destination)
{
	const std::byte one = std::byte(255);
	switch (format) {
	case Format::Rgb8:
		for (size_t i = 0; i < source.size(); i += colorTexelSize) {
			const std::byte texel[colorTexelSize] = {source[i], source[i + 1], source[i + 2], one};
			std::memcpy(destination + i, texel, colorTexelSize);
		}
		break;
	case Format::Luminance8:
		for (size_t i = 0; i < source.size(); i++) {
			const std::byte texel[colorTexelSize] = {source[i], source[i], source[i], one};
			std::memcpy(destination + i * colorTexelSize, texel, colorTexelSize);
		}
		break;
	default:
		for (size_t i = 0; i < source.size(); i++) {
			const std::byte texel[colorTexelSize] = {one, one, one, source[i]};
			std::memcpy(destination + i * colorTexelSize, texel, colorTexelSize);
		}
		break;
	}
}

bool fits(const TextureData& texture, TextureKind kind)
{
	switch (kind) {
	case TextureKind::Cube:
		return texture.cube;
	case TextureKind::Unfiltered:
		return !texture.cube && !texture.multisampled;
	case TextureKind::Multisampled:
		return texture.multisampled;
	default:
		return !texture.cube && !texture.multisampled && !texture.depth;
	}
}

void reflect(std::string_view code, ShaderData& shader)
{
	constexpr std::string_view marker = ") @group(1) var ";
	constexpr std::string_view separator = " : ";
	bool sampled[maxTextures] = {};

	for (size_t at = code.find(marker); at != std::string_view::npos; at = code.find(marker, at + 1)) {
		uint32_t binding = 0;
		const size_t number = code.rfind('(', at) + 1;
		const size_t type = code.find(separator, at) + separator.size();
		const size_t end = code.find(';', at);
		if (std::from_chars(code.data() + number, code.data() + at, binding).ec != std::errc() ||
			binding >= maxTextures * 2 || type > end || end == std::string_view::npos) {
			throw std::invalid_argument("Shader binding is not supported");
		}

		const std::string_view name = code.substr(type, end - type);
		const uint32_t slot = binding / 2;
		if (binding % 2) {
			sampled[slot] = true;
		}
		else if (name == "texture_2d<f32>") {
			shader.textures[slot] = TextureKind::Unfiltered;
		}
		else if (name == "texture_cube<f32>") {
			shader.textures[slot] = TextureKind::Cube;
		}
		else if (name == "texture_multisampled_2d<f32>") {
			shader.textures[slot] = TextureKind::Multisampled;
		}
		else {
			throw std::invalid_argument("Shader texture type is not supported");
		}
	}

	for (uint32_t i = 0; i < maxTextures; i++) {
		if (sampled[i] && shader.textures[i] == TextureKind::Unfiltered) {
			shader.textures[i] = TextureKind::Filtered;
		}
	}
}

WGPUVertexFormat toFormat(AttributeFormat format)
{
	switch (format) {
	case AttributeFormat::Float1:
		return WGPUVertexFormat_Float32;
	case AttributeFormat::Float2:
		return WGPUVertexFormat_Float32x2;
	case AttributeFormat::Float3:
		return WGPUVertexFormat_Float32x3;
	case AttributeFormat::Unorm8x4:
		return WGPUVertexFormat_Unorm8x4;
	default:
		return WGPUVertexFormat_Float32x4;
	}
}

WGPUPrimitiveTopology toTopology(Topology topology)
{
	switch (topology) {
	case Topology::TriangleStrip:
		return WGPUPrimitiveTopology_TriangleStrip;
	case Topology::LineList:
		return WGPUPrimitiveTopology_LineList;
	case Topology::LineStrip:
		return WGPUPrimitiveTopology_LineStrip;
	case Topology::PointList:
		return WGPUPrimitiveTopology_PointList;
	default:
		return WGPUPrimitiveTopology_TriangleList;
	}
}

WGPUAddressMode toAddress(Address address)
{
	switch (address) {
	case Address::Mirror:
		return WGPUAddressMode_MirrorRepeat;
	case Address::Clamp:
	case Address::Border:
		return WGPUAddressMode_ClampToEdge;
	default:
		return WGPUAddressMode_Repeat;
	}
}

WGPUCompareFunction toCompare(Compare compare)
{
	switch (compare) {
	case Compare::Never:
		return WGPUCompareFunction_Never;
	case Compare::Less:
		return WGPUCompareFunction_Less;
	case Compare::Equal:
		return WGPUCompareFunction_Equal;
	case Compare::LessEqual:
		return WGPUCompareFunction_LessEqual;
	case Compare::Greater:
		return WGPUCompareFunction_Greater;
	case Compare::NotEqual:
		return WGPUCompareFunction_NotEqual;
	case Compare::GreaterEqual:
		return WGPUCompareFunction_GreaterEqual;
	default:
		return WGPUCompareFunction_Always;
	}
}

WGPUBlendFactor toFactor(BlendFactor factor)
{
	switch (factor) {
	case BlendFactor::One:
		return WGPUBlendFactor_One;
	case BlendFactor::SourceAlpha:
		return WGPUBlendFactor_SrcAlpha;
	case BlendFactor::InverseSourceAlpha:
		return WGPUBlendFactor_OneMinusSrcAlpha;
	case BlendFactor::SourceColor:
		return WGPUBlendFactor_Src;
	case BlendFactor::InverseSourceColor:
		return WGPUBlendFactor_OneMinusSrc;
	case BlendFactor::DestinationColor:
		return WGPUBlendFactor_Dst;
	case BlendFactor::InverseDestinationColor:
		return WGPUBlendFactor_OneMinusDst;
	case BlendFactor::DestinationAlpha:
		return WGPUBlendFactor_DstAlpha;
	case BlendFactor::InverseDestinationAlpha:
		return WGPUBlendFactor_OneMinusDstAlpha;
	default:
		return WGPUBlendFactor_Zero;
	}
}

WGPUStencilOperation toOperation(StencilOperation operation)
{
	switch (operation) {
	case StencilOperation::IncrementWrap:
		return WGPUStencilOperation_IncrementWrap;
	case StencilOperation::DecrementWrap:
		return WGPUStencilOperation_DecrementWrap;
	case StencilOperation::Zero:
		return WGPUStencilOperation_Zero;
	case StencilOperation::Replace:
		return WGPUStencilOperation_Replace;
	case StencilOperation::IncrementClamp:
		return WGPUStencilOperation_IncrementClamp;
	case StencilOperation::DecrementClamp:
		return WGPUStencilOperation_DecrementClamp;
	case StencilOperation::Invert:
		return WGPUStencilOperation_Invert;
	default:
		return WGPUStencilOperation_Keep;
	}
}

WGPUStencilFaceState toStencil(const StencilState& stencil, const StencilFace& face)
{
	if (!stencil.enabled) {
		return {
			.compare = WGPUCompareFunction_Always,
			.failOp = WGPUStencilOperation_Keep,
			.depthFailOp = WGPUStencilOperation_Keep,
			.passOp = WGPUStencilOperation_Keep,
		};
	}
	return {
		.compare = toCompare(stencil.compare),
		.failOp = toOperation(face.fail),
		.depthFailOp = toOperation(face.depthFail),
		.passOp = toOperation(face.pass),
	};
}

WGPUCullMode toCull(Cull cull)
{
	switch (cull) {
	case Cull::Back:
		return WGPUCullMode_Back;
	case Cull::Front:
		return WGPUCullMode_Front;
	default:
		return WGPUCullMode_None;
	}
}

WGPUBufferUsage toUsage(BufferUsage usage)
{
	switch (usage) {
	case BufferUsage::Index:
		return WGPUBufferUsage_Index;
	case BufferUsage::Uniform:
		return WGPUBufferUsage_Uniform;
	default:
		return WGPUBufferUsage_Vertex;
	}
}

WGPUIndexFormat toFormat(IndexFormat format)
{
	return format == IndexFormat::Uint16 ? WGPUIndexFormat_Uint16 : WGPUIndexFormat_Uint32;
}

} // namespace

size_t TextureKeyHash::operator()(const TextureKey& key) const
{
	size_t hash = std::hash<WGPUBindGroupLayout>()(key.layout);
	for (uint32_t i = 0; i < maxTextures; i++) {
		hash = combine(hash, key.textures[i]);
		hash = combine(hash, std::hash<WGPUSampler>()(key.samplers[i]));
	}
	return hash;
}

void requestDevice(void (*completed)())
{
	connection.completed = completed;
	connection.instance = wgpuCreateInstance(nullptr);

	WGPURequestAdapterOptions options = WGPU_REQUEST_ADAPTER_OPTIONS_INIT;
	options.powerPreference = WGPUPowerPreference_HighPerformance;
	WGPURequestAdapterCallbackInfo callbackInfo = WGPU_REQUEST_ADAPTER_CALLBACK_INFO_INIT;
	callbackInfo.mode = WGPUCallbackMode_AllowSpontaneous;
	callbackInfo.callback = adapterReceived;
	wgpuInstanceRequestAdapter(connection.instance, &options, callbackInfo);
}

std::unique_ptr<Device> createDevice(const DeviceDesc&)
{
	return std::make_unique<WebGpuDevice>();
}

WebGpuDevice::WebGpuDevice() : device(connection.device)
{
	if (!device) {
		throw std::runtime_error(connection.failure.empty() ? "No WebGPU device" : connection.failure);
	}
	queue = wgpuDeviceGetQueue(device);

	WGPUAdapterInfo info = WGPU_ADAPTER_INFO_INIT;
	if (wgpuAdapterGetInfo(connection.adapter, &info) == WGPUStatus_Success) {
		description.vendor = toString(info.vendor);
		description.renderer = toString(info.device);
		description.version = toString(info.architecture);
		description.driverVersion = toString(info.description);
		wgpuAdapterInfoFreeMembers(info);
	}

	WGPULimits limits = WGPU_LIMITS_INIT;
	wgpuDeviceGetLimits(device, &limits);
	uniformAlignment = limits.minUniformBufferOffsetAlignment;
	maxTextureDimension2D = limits.maxTextureDimension2D;
	supportedSampleCounts = 1 | multisampleCount;

	createLayouts();
	copyModule = compile(copyCode);
	alphaCopy = createCopy(colorFormat, "fragmentAlpha");

	std::byte zero[sharedBlockSize] = {};
	fallbackUniform = createBuffer(BufferUsage::Uniform, zero);

	std::byte white[cubeFaces * colorTexelSize];
	std::ranges::fill(white, std::byte(255));
	const Texture flat = createTexture({.width = 1, .height = 1}, std::span(white).first(colorTexelSize));
	fallbackTextures[static_cast<size_t>(TextureKind::Filtered)] = flat;
	fallbackTextures[static_cast<size_t>(TextureKind::Unfiltered)] = flat;
	fallbackTextures[static_cast<size_t>(TextureKind::Cube)] =
		createTexture({.width = 1, .height = 1, .cube = true}, white);

	WGPUTextureDescriptor textureInfo = WGPU_TEXTURE_DESCRIPTOR_INIT;
	textureInfo.usage = WGPUTextureUsage_TextureBinding | WGPUTextureUsage_RenderAttachment;
	textureInfo.size = {1, 1, 1};
	textureInfo.format = colorFormat;
	textureInfo.sampleCount = multisampleCount;
	fallbackTextures[static_cast<size_t>(TextureKind::Multisampled)] = {
		textures.insert(allocateTexture(textureInfo, WGPUTextureViewDimension_2D, WGPUTextureAspect_All))
	};
}

WebGpuDevice::~WebGpuDevice()
{
	if (frame) {
		wgpuCommandEncoderRelease(frame);
	}
	for (const Retired& item : retired) {
		release(item);
	}
	for (WGPUBindGroup group : std::views::values(uniformGroups)) {
		wgpuBindGroupRelease(group);
	}
	for (WGPUBindGroup group : std::views::values(textureGroups)) {
		wgpuBindGroupRelease(group);
	}
	for (WGPUSampler created : std::views::values(samplers)) {
		wgpuSamplerRelease(created);
	}
	for (SwapchainData& swapchain : swapchains) {
		if (swapchain.surface) {
			wgpuSurfaceUnconfigure(swapchain.surface);
		}
	}
	for (const PipelineData& created : pipelines) {
		for (WGPURenderPipeline variant : created.variants) {
			if (variant) {
				wgpuRenderPipelineRelease(variant);
			}
		}
	}
	for (const ShaderData& created : shaders) {
		wgpuShaderModuleRelease(created.module);
	}
	for (const CopyData& created : std::views::values(blits)) {
		wgpuBindGroupLayoutRelease(created.layout);
		wgpuRenderPipelineRelease(created.pipeline);
	}
	if (alphaCopy.pipeline) {
		wgpuBindGroupLayoutRelease(alphaCopy.layout);
		wgpuRenderPipelineRelease(alphaCopy.pipeline);
	}
	if (copyModule) {
		wgpuShaderModuleRelease(copyModule);
	}
	release({.buffer = blitRegions});
	for (const TextureData& texture : textures) {
		if (texture.view) {
			wgpuTextureViewRelease(texture.view);
		}
		release({.texture = texture.texture});
	}
	for (const TargetData& target : targets) {
		for (WGPUTextureView view : {target.colorView, target.multisampleView, target.depthView}) {
			if (view) {
				wgpuTextureViewRelease(view);
			}
		}
		for (WGPUTexture texture : {target.color, target.multisample, target.depth}) {
			release({.texture = texture});
		}
	}
	for (const BufferData& buffer : buffers) {
		release({.buffer = buffer.buffer});
	}
	for (const LayoutData& created : std::views::values(layouts)) {
		wgpuPipelineLayoutRelease(created.pipeline);
		wgpuBindGroupLayoutRelease(created.textures);
	}
	if (uniformLayout) {
		wgpuBindGroupLayoutRelease(uniformLayout);
	}
	wgpuQueueRelease(queue);
}

void* WebGpuDevice::presentationInstance() const
{
	return connection.instance;
}

void WebGpuDevice::check()
{
	if (!connection.failure.empty()) {
		throw std::runtime_error(std::exchange(connection.failure, {}));
	}
}

void WebGpuDevice::createLayouts()
{
	WGPUBindGroupLayoutEntry entries[uniformBlockCount];
	for (uint32_t i = 0; i < uniformBlockCount; i++) {
		entries[i] = WGPU_BIND_GROUP_LAYOUT_ENTRY_INIT;
		entries[i].binding = i;
		entries[i].visibility = stages;
		entries[i].buffer.type = WGPUBufferBindingType_Uniform;
		entries[i].buffer.hasDynamicOffset = true;
	}
	WGPUBindGroupLayoutDescriptor layoutInfo = WGPU_BIND_GROUP_LAYOUT_DESCRIPTOR_INIT;
	layoutInfo.entryCount = uniformBlockCount;
	layoutInfo.entries = entries;
	uniformLayout = wgpuDeviceCreateBindGroupLayout(device, &layoutInfo);
}

WGPUBuffer WebGpuDevice::allocateBuffer(uint64_t size, WGPUBufferUsage usage, std::span<const std::byte> data)
{
	WGPUBufferDescriptor bufferInfo = WGPU_BUFFER_DESCRIPTOR_INIT;
	bufferInfo.usage = usage;
	bufferInfo.size = (size + bufferAlignment - 1) / bufferAlignment * bufferAlignment;
	bufferInfo.mappedAtCreation = !data.empty();
	WGPUBuffer buffer = wgpuDeviceCreateBuffer(device, &bufferInfo);
	if (!buffer) {
		throw std::runtime_error("wgpuDeviceCreateBuffer failed");
	}
	if (!data.empty()) {
		std::memcpy(wgpuBufferGetMappedRange(buffer, 0, bufferInfo.size), data.data(), data.size());
		wgpuBufferUnmap(buffer);
	}
	return buffer;
}

TextureData WebGpuDevice::allocateTexture(
	const WGPUTextureDescriptor& textureInfo, WGPUTextureViewDimension dimension, WGPUTextureAspect aspect
)
{
	TextureData data = {
		.texture = wgpuDeviceCreateTexture(device, &textureInfo),
		.width = textureInfo.size.width,
		.height = textureInfo.size.height,
		.levels = textureInfo.mipLevelCount,
		.cube = dimension == WGPUTextureViewDimension_Cube,
		.multisampled = textureInfo.sampleCount > 1,
	};
	WGPUTextureViewDescriptor viewInfo = WGPU_TEXTURE_VIEW_DESCRIPTOR_INIT;
	viewInfo.dimension = dimension;
	viewInfo.aspect = aspect;
	data.view = wgpuTextureCreateView(data.texture, &viewInfo);
	return data;
}

WGPUShaderModule WebGpuDevice::compile(std::string_view code)
{
	WGPUShaderSourceWGSL source = WGPU_SHADER_SOURCE_WGSL_INIT;
	source.code = toView(code);
	WGPUShaderModuleDescriptor moduleInfo = WGPU_SHADER_MODULE_DESCRIPTOR_INIT;
	moduleInfo.nextInChain = &source.chain;
	return wgpuDeviceCreateShaderModule(device, &moduleInfo);
}

CopyData WebGpuDevice::createCopy(WGPUTextureFormat format, std::string_view entry)
{
	WGPUColorTargetState target = WGPU_COLOR_TARGET_STATE_INIT;
	target.format = format;
	WGPUFragmentState fragment = WGPU_FRAGMENT_STATE_INIT;
	fragment.module = copyModule;
	fragment.entryPoint = toView(entry);
	fragment.targetCount = 1;
	fragment.targets = &target;

	WGPURenderPipelineDescriptor pipelineInfo = WGPU_RENDER_PIPELINE_DESCRIPTOR_INIT;
	pipelineInfo.vertex.module = copyModule;
	pipelineInfo.fragment = &fragment;
	CopyData data = {.pipeline = wgpuDeviceCreateRenderPipeline(device, &pipelineInfo)};
	data.layout = wgpuRenderPipelineGetBindGroupLayout(data.pipeline, 0);
	return data;
}

void WebGpuDevice::submit(WGPUCommandEncoder commands)
{
	WGPUCommandBuffer finished = wgpuCommandEncoderFinish(commands, nullptr);
	wgpuQueueSubmit(queue, 1, &finished);
	wgpuCommandBufferRelease(finished);
	wgpuCommandEncoderRelease(commands);
}

void WebGpuDevice::resolve(WGPUCommandEncoder commands, const TargetData& target)
{
	if (target.targetDesc.samples == 1) {
		return;
	}
	WGPURenderPassColorAttachment color = WGPU_RENDER_PASS_COLOR_ATTACHMENT_INIT;
	color.view = target.multisampleView;
	color.resolveTarget = target.colorView;
	color.loadOp = WGPULoadOp_Load;
	color.storeOp = WGPUStoreOp_Store;
	WGPURenderPassDescriptor passInfo = WGPU_RENDER_PASS_DESCRIPTOR_INIT;
	passInfo.colorAttachmentCount = 1;
	passInfo.colorAttachments = &color;
	WGPURenderPassEncoder encoder = wgpuCommandEncoderBeginRenderPass(commands, &passInfo);
	wgpuRenderPassEncoderEnd(encoder);
	wgpuRenderPassEncoderRelease(encoder);
}

void WebGpuDevice::release(const Retired& item)
{
	if (item.buffer) {
		wgpuBufferDestroy(item.buffer);
		wgpuBufferRelease(item.buffer);
	}
	if (item.texture) {
		wgpuTextureDestroy(item.texture);
		wgpuTextureRelease(item.texture);
	}
}

void WebGpuDevice::retire(const Retired& item)
{
	if (frame) {
		retired.push_back(item);
	}
	else {
		release(item);
	}
}

Buffer WebGpuDevice::createBuffer(BufferUsage usage, std::span<const std::byte> data)
{
	const bool uniform = usage == BufferUsage::Uniform;
	const uint64_t size = data.size() + (uniform ? sharedBlockSize : 0);
	return {buffers.insert({.buffer = allocateBuffer(size, toUsage(usage), data), .uniform = uniform})};
}

Texture WebGpuDevice::createTexture(const TextureDesc& textureDesc, std::span<const std::byte> pixels)
{
	if (textureDesc.width == 0 || textureDesc.height == 0 || textureDesc.width > maxTextureDimension2D ||
		textureDesc.height > maxTextureDimension2D || textureDesc.levels == 0 ||
		textureDesc.levels > static_cast<uint32_t>(std::bit_width(std::max(textureDesc.width, textureDesc.height)))) {
		throw std::invalid_argument("Texture size is not supported");
	}

	const uint32_t layers = textureDesc.cube ? cubeFaces : 1;
	size_t expected = 0;
	for (uint32_t level = 0; level < textureDesc.levels; level++) {
		const uint32_t width = std::max(1u, textureDesc.width >> level);
		const uint32_t height = std::max(1u, textureDesc.height >> level);
		expected += static_cast<size_t>(width) * height * texelSize(textureDesc.format) * layers;
	}
	if (pixels.size() != expected) {
		throw std::invalid_argument("Texture data size does not match the texture");
	}

	WGPUTextureDescriptor textureInfo = WGPU_TEXTURE_DESCRIPTOR_INIT;
	textureInfo.usage = WGPUTextureUsage_TextureBinding | WGPUTextureUsage_CopyDst;
	textureInfo.size = {textureDesc.width, textureDesc.height, layers};
	textureInfo.format = colorFormat;
	textureInfo.mipLevelCount = textureDesc.levels;
	TextureData texture = allocateTexture(
		textureInfo,
		textureDesc.cube ? WGPUTextureViewDimension_Cube : WGPUTextureViewDimension_2D,
		WGPUTextureAspect_All
	);

	std::vector<std::byte> converted;
	size_t offset = 0;
	for (uint32_t layer = 0; layer < layers; layer++) {
		for (uint32_t level = 0; level < textureDesc.levels; level++) {
			const uint32_t width = std::max(1u, textureDesc.width >> level);
			const uint32_t height = std::max(1u, textureDesc.height >> level);
			const size_t size = static_cast<size_t>(width) * height * colorTexelSize;
			const std::span<const std::byte> source =
				pixels.subspan(offset, size / colorTexelSize * texelSize(textureDesc.format));
			const std::byte* data = source.data();
			if (textureDesc.format != Format::Rgba8) {
				converted.resize(size);
				convert(textureDesc.format, source, converted.data());
				data = converted.data();
			}

			WGPUTexelCopyTextureInfo destination = WGPU_TEXEL_COPY_TEXTURE_INFO_INIT;
			destination.texture = texture.texture;
			destination.mipLevel = level;
			destination.origin = {0, 0, layer};
			const WGPUTexelCopyBufferLayout dataLayout = {
				.offset = 0, .bytesPerRow = width * colorTexelSize, .rowsPerImage = height
			};
			const WGPUExtent3D writeSize = {width, height, 1};
			wgpuQueueWriteTexture(queue, &destination, data, size, &dataLayout, &writeSize);
			offset += source.size();
		}
	}
	return {textures.insert(texture)};
}

Texture WebGpuDevice::createAlphaTexture(Texture texture)
{
	const TextureData& source = textures[texture.index];
	WGPUTextureDescriptor textureInfo = WGPU_TEXTURE_DESCRIPTOR_INIT;
	textureInfo.usage = WGPUTextureUsage_TextureBinding | WGPUTextureUsage_RenderAttachment;
	textureInfo.size = {source.width, source.height, 1};
	textureInfo.format = colorFormat;
	textureInfo.mipLevelCount = source.levels;
	TextureData alpha = allocateTexture(textureInfo, WGPUTextureViewDimension_2D, WGPUTextureAspect_All);

	WGPUCommandEncoder commands = wgpuDeviceCreateCommandEncoder(device, nullptr);
	for (uint32_t level = 0; level < source.levels; level++) {
		WGPUTextureViewDescriptor viewInfo = WGPU_TEXTURE_VIEW_DESCRIPTOR_INIT;
		viewInfo.dimension = WGPUTextureViewDimension_2D;
		viewInfo.baseMipLevel = level;
		viewInfo.mipLevelCount = 1;
		viewInfo.baseArrayLayer = 0;
		viewInfo.arrayLayerCount = 1;
		WGPUTextureView from = wgpuTextureCreateView(source.texture, &viewInfo);
		WGPUTextureView to = wgpuTextureCreateView(alpha.texture, &viewInfo);

		WGPUBindGroupEntry entry = WGPU_BIND_GROUP_ENTRY_INIT;
		entry.textureView = from;
		WGPUBindGroupDescriptor groupInfo = WGPU_BIND_GROUP_DESCRIPTOR_INIT;
		groupInfo.layout = alphaCopy.layout;
		groupInfo.entryCount = 1;
		groupInfo.entries = &entry;
		WGPUBindGroup group = wgpuDeviceCreateBindGroup(device, &groupInfo);

		WGPURenderPassColorAttachment color = WGPU_RENDER_PASS_COLOR_ATTACHMENT_INIT;
		color.view = to;
		color.loadOp = WGPULoadOp_Clear;
		color.storeOp = WGPUStoreOp_Store;
		WGPURenderPassDescriptor passInfo = WGPU_RENDER_PASS_DESCRIPTOR_INIT;
		passInfo.colorAttachmentCount = 1;
		passInfo.colorAttachments = &color;
		WGPURenderPassEncoder encoder = wgpuCommandEncoderBeginRenderPass(commands, &passInfo);
		wgpuRenderPassEncoderSetPipeline(encoder, alphaCopy.pipeline);
		wgpuRenderPassEncoderSetBindGroup(encoder, 0, group, 0, nullptr);
		wgpuRenderPassEncoderDraw(encoder, 3, 1, 0, 0);
		wgpuRenderPassEncoderEnd(encoder);

		wgpuRenderPassEncoderRelease(encoder);
		wgpuBindGroupRelease(group);
		wgpuTextureViewRelease(to);
		wgpuTextureViewRelease(from);
	}
	submit(commands);
	return {textures.insert(alpha)};
}

Shader WebGpuDevice::shader(std::span<const uint32_t> code)
{
	std::vector<uint32_t> key(code.begin(), code.end());
	if (auto entry = shaderCache.find(key); entry != shaderCache.end()) {
		return entry->second;
	}
	const char* text = reinterpret_cast<const char*>(code.data());
	const std::string_view source(text, std::find(text, text + code.size_bytes(), '\0'));
	ShaderData data = {.module = compile(source)};
	reflect(source, data);
	shaders.push_back(data);
	return shaderCache[std::move(key)] = {static_cast<uint32_t>(shaders.size())};
}

Target WebGpuDevice::createTarget(const TargetDesc& targetDesc)
{
	if (targetDesc.width == 0 || targetDesc.height == 0 || targetDesc.width > maxTextureDimension2D ||
		targetDesc.height > maxTextureDimension2D) {
		throw std::invalid_argument("Target size is not supported");
	}

	WGPUTextureDescriptor textureInfo = WGPU_TEXTURE_DESCRIPTOR_INIT;
	textureInfo.usage = WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_TextureBinding;
	textureInfo.size = {targetDesc.width, targetDesc.height, 1};
	textureInfo.format = colorFormat;

	TargetData target = {.targetDesc = targetDesc};
	const TextureData color = allocateTexture(textureInfo, WGPUTextureViewDimension_2D, WGPUTextureAspect_All);
	target.color = color.texture;
	target.colorView = color.view;

	textureInfo.sampleCount = targetDesc.samples;
	if (targetDesc.samples > 1) {
		textureInfo.usage = WGPUTextureUsage_RenderAttachment;
		const TextureData multisample =
			allocateTexture(textureInfo, WGPUTextureViewDimension_2D, WGPUTextureAspect_All);
		target.multisample = multisample.texture;
		target.multisampleView = multisample.view;
	}

	textureInfo.usage = WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_TextureBinding;
	textureInfo.format = depthFormat;
	const TextureData depth = allocateTexture(textureInfo, WGPUTextureViewDimension_2D, WGPUTextureAspect_All);
	target.depth = depth.texture;
	target.depthView = depth.view;

	WGPUTextureViewDescriptor viewInfo = WGPU_TEXTURE_VIEW_DESCRIPTOR_INIT;
	viewInfo.dimension = WGPUTextureViewDimension_2D;
	viewInfo.aspect = WGPUTextureAspect_DepthOnly;
	TextureData sampled = {
		.view = wgpuTextureCreateView(target.depth, &viewInfo),
		.width = targetDesc.width,
		.height = targetDesc.height,
		.multisampled = targetDesc.samples > 1,
		.depth = true,
	};
	target.depthTexture = {textures.insert(sampled)};
	return {targets.insert(target)};
}

Texture WebGpuDevice::depthTexture(Target target)
{
	return targets[target.index].depthTexture;
}

Swapchain WebGpuDevice::createSwapchain(uint64_t surface)
{
	SwapchainData data = {.surface = reinterpret_cast<WGPUSurface>(static_cast<uintptr_t>(surface))};
	WGPUSurfaceCapabilities capabilities = WGPU_SURFACE_CAPABILITIES_INIT;
	if (wgpuSurfaceGetCapabilities(data.surface, connection.adapter, &capabilities) != WGPUStatus_Success) {
		throw std::runtime_error("wgpuSurfaceGetCapabilities failed");
	}
	const std::span<const WGPUTextureFormat> formats(capabilities.formats, capabilities.formatCount);
	const auto format = std::ranges::find_if(formats, [](WGPUTextureFormat candidate) {
		return candidate == WGPUTextureFormat_BGRA8Unorm || candidate == WGPUTextureFormat_RGBA8Unorm;
	});
	if (format != formats.end()) {
		data.format = *format;
	}
	wgpuSurfaceCapabilitiesFreeMembers(capabilities);
	if (data.format == WGPUTextureFormat_Undefined) {
		throw std::runtime_error("No 8-bit UNORM surface format");
	}

	WGPUSurfaceConfiguration configuration = WGPU_SURFACE_CONFIGURATION_INIT;
	configuration.device = device;
	configuration.format = data.format;
	configuration.usage = WGPUTextureUsage_RenderAttachment;
	configuration.alphaMode = WGPUCompositeAlphaMode_Opaque;
	configuration.presentMode = WGPUPresentMode_Fifo;
	wgpuSurfaceConfigure(data.surface, &configuration);

	if (!blits.contains(data.format)) {
		blits[data.format] = createCopy(data.format, "fragmentBlit");
	}
	return {swapchains.insert(std::move(data))};
}

Pipeline WebGpuDevice::pipeline(const PipelineDesc& pipelineDesc)
{
	if (auto entry = pipelineCache.find(pipelineDesc); entry != pipelineCache.end()) {
		return entry->second;
	}

	PipelineData data = {.pipelineDesc = pipelineDesc};
	const ShaderData& vertex = shaders[pipelineDesc.vertex.index - 1];
	const ShaderData& fragment = shaders[pipelineDesc.fragment.index - 1];
	for (uint32_t i = 0; i < maxTextures; i++) {
		data.kinds[i] = vertex.textures[i] ? *vertex.textures[i] : fragment.textures[i].value_or(TextureKind::Filtered);
	}
	data.layout = &layout(data.kinds);
	pipelines.push_back(data);
	return pipelineCache[pipelineDesc] = {static_cast<uint32_t>(pipelines.size())};
}

void WebGpuDevice::destroy(Buffer buffer)
{
	BufferData data = buffers.take(buffer.index);
	if (data.uniform) {
		std::erase_if(uniformGroups, [&](const auto& entry) {
			if (static_cast<uint32_t>(entry.first) != buffer.index &&
				static_cast<uint32_t>(entry.first >> 32) != buffer.index) {
				return false;
			}
			wgpuBindGroupRelease(entry.second);
			return true;
		});
	}
	retire({.buffer = data.buffer});
}

void WebGpuDevice::destroy(Texture texture)
{
	std::erase_if(textureGroups, [&](const auto& entry) {
		if (std::ranges::find(entry.first.textures, texture.index) == std::end(entry.first.textures)) {
			return false;
		}
		wgpuBindGroupRelease(entry.second);
		return true;
	});
	TextureData data = textures.take(texture.index);
	wgpuTextureViewRelease(data.view);
	retire({.texture = data.texture});
}

void WebGpuDevice::destroy(Target target)
{
	TargetData data = targets.take(target.index);
	destroy(data.depthTexture);
	for (WGPUTextureView view : {data.colorView, data.multisampleView, data.depthView}) {
		if (view) {
			wgpuTextureViewRelease(view);
		}
	}
	for (WGPUTexture texture : {data.color, data.multisample, data.depth}) {
		retire({.texture = texture});
	}
}

void WebGpuDevice::destroy(Swapchain swapchain)
{
	SwapchainData data = swapchains.take(swapchain.index);
	wgpuSurfaceUnconfigure(data.surface);
}

const LayoutData& WebGpuDevice::layout(const TextureKinds& kinds)
{
	LayoutData& data = layouts[kinds];
	if (data.pipeline) {
		return data;
	}

	WGPUBindGroupLayoutEntry entries[maxTextures * 2];
	for (uint32_t i = 0; i < maxTextures; i++) {
		const bool filtered = kinds[i] == TextureKind::Filtered || kinds[i] == TextureKind::Cube;
		WGPUBindGroupLayoutEntry& texture = entries[i * 2];
		texture = WGPU_BIND_GROUP_LAYOUT_ENTRY_INIT;
		texture.binding = i * 2;
		texture.visibility = stages;
		texture.texture.sampleType = filtered ? WGPUTextureSampleType_Float : WGPUTextureSampleType_UnfilterableFloat;
		texture.texture.viewDimension =
			kinds[i] == TextureKind::Cube ? WGPUTextureViewDimension_Cube : WGPUTextureViewDimension_2D;
		texture.texture.multisampled = kinds[i] == TextureKind::Multisampled;

		WGPUBindGroupLayoutEntry& sampled = entries[i * 2 + 1];
		sampled = WGPU_BIND_GROUP_LAYOUT_ENTRY_INIT;
		sampled.binding = i * 2 + 1;
		sampled.visibility = stages;
		sampled.sampler.type = WGPUSamplerBindingType_Filtering;
	}
	WGPUBindGroupLayoutDescriptor layoutInfo = WGPU_BIND_GROUP_LAYOUT_DESCRIPTOR_INIT;
	layoutInfo.entryCount = maxTextures * 2;
	layoutInfo.entries = entries;
	data.textures = wgpuDeviceCreateBindGroupLayout(device, &layoutInfo);

	const WGPUBindGroupLayout groups[2] = {uniformLayout, data.textures};
	WGPUPipelineLayoutDescriptor pipelineLayoutInfo = WGPU_PIPELINE_LAYOUT_DESCRIPTOR_INIT;
	pipelineLayoutInfo.bindGroupLayoutCount = 2;
	pipelineLayoutInfo.bindGroupLayouts = groups;
	data.pipeline = wgpuDeviceCreatePipelineLayout(device, &pipelineLayoutInfo);
	return data;
}

WGPURenderPipeline WebGpuDevice::renderPipeline(PipelineData& data, IndexFormat format)
{
	const PipelineDesc& pipelineDesc = data.pipelineDesc;
	const bool strip = pipelineDesc.topology == Topology::TriangleStrip || pipelineDesc.topology == Topology::LineStrip;
	WGPURenderPipeline& variant = data.variants[strip ? static_cast<size_t>(format) : 0];
	if (variant) {
		return variant;
	}

	WGPUVertexAttribute attributes[maxAttributes];
	WGPUVertexBufferLayout streams[maxStreams];
	uint32_t count = 0;
	for (uint32_t stream = 0; stream < pipelineDesc.layout.streamCount; stream++) {
		const uint32_t first = count;
		for (uint32_t i = 0; i < pipelineDesc.layout.attributeCount; i++) {
			const VertexAttribute& attribute = pipelineDesc.layout.attributes[i];
			if (attribute.stream == stream) {
				attributes[count] = WGPU_VERTEX_ATTRIBUTE_INIT;
				attributes[count].format = toFormat(attribute.format);
				attributes[count].offset = attribute.offset;
				attributes[count].shaderLocation = attribute.location;
				count++;
			}
		}
		streams[stream] = WGPU_VERTEX_BUFFER_LAYOUT_INIT;
		streams[stream].stepMode =
			pipelineDesc.layout.streams[stream].instanced ? WGPUVertexStepMode_Instance : WGPUVertexStepMode_Vertex;
		streams[stream].arrayStride = pipelineDesc.layout.streams[stream].stride;
		streams[stream].attributeCount = count - first;
		streams[stream].attributes = attributes + first;
	}

	const bool polygons =
		pipelineDesc.topology == Topology::TriangleList || pipelineDesc.topology == Topology::TriangleStrip;
	WGPUDepthStencilState depthStencil = WGPU_DEPTH_STENCIL_STATE_INIT;
	depthStencil.format = depthFormat;
	depthStencil.depthWriteEnabled = pipelineDesc.depth.write ? WGPUOptionalBool_True : WGPUOptionalBool_False;
	depthStencil.depthCompare = toCompare(pipelineDesc.depth.compare);
	depthStencil.stencilFront = toStencil(pipelineDesc.stencil, pipelineDesc.stencil.front);
	depthStencil.stencilBack = toStencil(pipelineDesc.stencil, pipelineDesc.stencil.back);
	depthStencil.stencilReadMask = stencilMask;
	depthStencil.stencilWriteMask = stencilMask;
	if (polygons) {
		depthStencil.depthBias = static_cast<int32_t>(std::lround(pipelineDesc.depth.bias));
		depthStencil.depthBiasSlopeScale = pipelineDesc.depth.slopeBias;
	}

	const WGPUBlendComponent component = {
		.operation = WGPUBlendOperation_Add,
		.srcFactor = toFactor(pipelineDesc.blend.source),
		.dstFactor = toFactor(pipelineDesc.blend.destination),
	};
	const WGPUBlendState blend = {.color = component, .alpha = component};
	WGPUColorTargetState target = WGPU_COLOR_TARGET_STATE_INIT;
	target.format = colorFormat;
	target.blend = pipelineDesc.blend.enabled ? &blend : nullptr;
	target.writeMask = (pipelineDesc.colorMask.red ? WGPUColorWriteMask_Red : WGPUColorWriteMask_None) |
					   (pipelineDesc.colorMask.green ? WGPUColorWriteMask_Green : WGPUColorWriteMask_None) |
					   (pipelineDesc.colorMask.blue ? WGPUColorWriteMask_Blue : WGPUColorWriteMask_None) |
					   (pipelineDesc.colorMask.alpha ? WGPUColorWriteMask_Alpha : WGPUColorWriteMask_None);
	WGPUFragmentState fragment = WGPU_FRAGMENT_STATE_INIT;
	fragment.module = shaders[pipelineDesc.fragment.index - 1].module;
	fragment.targetCount = 1;
	fragment.targets = &target;

	WGPURenderPipelineDescriptor pipelineInfo = WGPU_RENDER_PIPELINE_DESCRIPTOR_INIT;
	pipelineInfo.layout = data.layout->pipeline;
	pipelineInfo.vertex.module = shaders[pipelineDesc.vertex.index - 1].module;
	pipelineInfo.vertex.bufferCount = pipelineDesc.layout.streamCount;
	pipelineInfo.vertex.buffers = streams;
	pipelineInfo.primitive.topology = toTopology(pipelineDesc.topology);
	pipelineInfo.primitive.stripIndexFormat = strip ? toFormat(format) : WGPUIndexFormat_Undefined;
	pipelineInfo.primitive.frontFace = WGPUFrontFace_CCW;
	pipelineInfo.primitive.cullMode = toCull(pipelineDesc.cull);
	pipelineInfo.depthStencil = &depthStencil;
	pipelineInfo.multisample.count = pipelineDesc.samples;
	pipelineInfo.fragment = &fragment;
	variant = wgpuDeviceCreateRenderPipeline(device, &pipelineInfo);
	return variant;
}

WGPUSampler WebGpuDevice::sampler(const SamplerDesc& samplerDesc)
{
	WGPUSampler& handle = samplers[samplerDesc];
	if (handle) {
		return handle;
	}

	const bool linear = samplerDesc.minify == Filter::Linear && samplerDesc.magnify == Filter::Linear &&
						samplerDesc.mip == MipFilter::Linear;
	WGPUSamplerDescriptor samplerInfo = WGPU_SAMPLER_DESCRIPTOR_INIT;
	samplerInfo.addressModeU = toAddress(samplerDesc.addressU);
	samplerInfo.addressModeV = toAddress(samplerDesc.addressV);
	samplerInfo.addressModeW = toAddress(samplerDesc.addressV);
	samplerInfo.magFilter = samplerDesc.magnify == Filter::Nearest ? WGPUFilterMode_Nearest : WGPUFilterMode_Linear;
	samplerInfo.minFilter = samplerDesc.minify == Filter::Nearest ? WGPUFilterMode_Nearest : WGPUFilterMode_Linear;
	samplerInfo.mipmapFilter =
		samplerDesc.mip == MipFilter::Linear ? WGPUMipmapFilterMode_Linear : WGPUMipmapFilterMode_Nearest;
	if (samplerDesc.mip == MipFilter::None) {
		samplerInfo.lodMaxClamp = nonMipmappedMaxLod;
	}
	if (linear && samplerDesc.anisotropy > 1.0f) {
		samplerInfo.maxAnisotropy = static_cast<uint16_t>(std::min(samplerDesc.anisotropy, maxSamplerAnisotropy));
	}
	handle = wgpuDeviceCreateSampler(device, &samplerInfo);
	return handle;
}

WGPUBindGroup WebGpuDevice::uniformGroup(Buffer shared, Buffer draw)
{
	WGPUBindGroup& group = uniformGroups[static_cast<uint64_t>(shared.index) << 32 | draw.index];
	if (group) {
		return group;
	}

	WGPUBindGroupEntry entries[uniformBlockCount] = {WGPU_BIND_GROUP_ENTRY_INIT, WGPU_BIND_GROUP_ENTRY_INIT};
	entries[0].binding = 0;
	entries[0].buffer = buffers[shared.index].buffer;
	entries[0].size = sharedBlockSize;
	entries[1].binding = 1;
	entries[1].buffer = buffers[draw.index].buffer;
	entries[1].size = drawBlockSize;
	WGPUBindGroupDescriptor groupInfo = WGPU_BIND_GROUP_DESCRIPTOR_INIT;
	groupInfo.layout = uniformLayout;
	groupInfo.entryCount = uniformBlockCount;
	groupInfo.entries = entries;
	group = wgpuDeviceCreateBindGroup(device, &groupInfo);
	return group;
}

WGPUBindGroup WebGpuDevice::textureGroup(const PipelineData& data, const TextureBinding* bindings)
{
	TextureKey key = {.layout = data.layout->textures};
	for (uint32_t i = 0; i < maxTextures; i++) {
		Texture bound = bindings[i].texture;
		if (!bound || !fits(textures[bound.index], data.kinds[i])) {
			bound = fallbackTextures[static_cast<size_t>(data.kinds[i])];
		}
		key.textures[i] = bound.index;
		key.samplers[i] = sampler(bindings[i].sampler);
	}
	WGPUBindGroup& group = textureGroups[key];
	if (group) {
		return group;
	}

	WGPUBindGroupEntry entries[maxTextures * 2];
	for (uint32_t i = 0; i < maxTextures; i++) {
		entries[i * 2] = WGPU_BIND_GROUP_ENTRY_INIT;
		entries[i * 2].binding = i * 2;
		entries[i * 2].textureView = textures[key.textures[i]].view;
		entries[i * 2 + 1] = WGPU_BIND_GROUP_ENTRY_INIT;
		entries[i * 2 + 1].binding = i * 2 + 1;
		entries[i * 2 + 1].sampler = key.samplers[i];
	}
	WGPUBindGroupDescriptor groupInfo = WGPU_BIND_GROUP_DESCRIPTOR_INIT;
	groupInfo.layout = key.layout;
	groupInfo.entryCount = maxTextures * 2;
	groupInfo.entries = entries;
	group = wgpuDeviceCreateBindGroup(device, &groupInfo);
	return group;
}

void WebGpuDevice::beginFrame()
{
	check();
	for (std::vector<Chunk>& usage : chunks) {
		for (Chunk& chunk : usage) {
			chunk.used = 0;
		}
	}
	frame = wgpuDeviceCreateCommandEncoder(device, nullptr);
}

Transient WebGpuDevice::allocate(BufferUsage usage, uint32_t size)
{
	const bool uniform = usage == BufferUsage::Uniform;
	const uint32_t alignment = uniform ? uniformAlignment : vertexAlignment;
	const uint32_t reserve = uniform ? sharedBlockSize : 0;
	std::vector<Chunk>& candidates = chunks[static_cast<size_t>(usage)];

	for (Chunk& chunk : candidates) {
		const uint32_t offset = (chunk.used + alignment - 1) / alignment * alignment;
		if (offset + size + reserve <= chunk.size) {
			chunk.used = offset + size;
			return {chunk.buffer, offset, buffers[chunk.buffer.index].mapped.get() + offset};
		}
	}

	uint32_t capacity = candidates.empty() ? initialChunkSize[static_cast<size_t>(usage)] : candidates.back().size * 2;
	capacity = std::max(capacity, size + reserve);
	capacity = (capacity + bufferAlignment - 1) / bufferAlignment * bufferAlignment;
	BufferData data = {
		.buffer = allocateBuffer(capacity, toUsage(usage) | WGPUBufferUsage_CopyDst, {}),
		.mapped = std::make_unique<std::byte[]>(capacity),
		.uniform = uniform,
	};
	Chunk chunk = {{buffers.insert(std::move(data))}, capacity, size};
	candidates.push_back(chunk);
	return {chunk.buffer, 0, buffers[chunk.buffer.index].mapped.get()};
}

void WebGpuDevice::render(const Pass& pass)
{
	const TargetData& target = targets[pass.target.index];

	WGPURenderPassColorAttachment color = WGPU_RENDER_PASS_COLOR_ATTACHMENT_INIT;
	color.view = target.targetDesc.samples > 1 ? target.multisampleView : target.colorView;
	color.loadOp = pass.clearColor ? WGPULoadOp_Clear : WGPULoadOp_Load;
	color.storeOp = WGPUStoreOp_Store;
	color.clearValue = {pass.color[0], pass.color[1], pass.color[2], pass.color[3]};

	WGPURenderPassDepthStencilAttachment depth = WGPU_RENDER_PASS_DEPTH_STENCIL_ATTACHMENT_INIT;
	depth.view = target.depthView;
	if (pass.sampleDepth) {
		depth.depthReadOnly = true;
		depth.stencilReadOnly = true;
	}
	else {
		depth.depthLoadOp = pass.clearDepth ? WGPULoadOp_Clear : WGPULoadOp_Load;
		depth.depthStoreOp = WGPUStoreOp_Store;
		depth.depthClearValue = pass.depth;
		depth.stencilLoadOp = pass.clearStencil ? WGPULoadOp_Clear : WGPULoadOp_Load;
		depth.stencilStoreOp = WGPUStoreOp_Store;
		depth.stencilClearValue = pass.stencil;
	}

	WGPURenderPassDescriptor passInfo = WGPU_RENDER_PASS_DESCRIPTOR_INIT;
	passInfo.colorAttachmentCount = 1;
	passInfo.colorAttachments = &color;
	passInfo.depthStencilAttachment = &depth;
	WGPURenderPassEncoder encoder = wgpuCommandEncoderBeginRenderPass(frame, &passInfo);

	WGPURenderPipeline boundPipeline = nullptr;
	const LayoutData* boundLayout = nullptr;
	const Draw* previous = nullptr;
	uint32_t boundReference = ~0u;
	Rect boundScissor;
	struct
	{
		Buffer buffer;
		uint32_t offset = 0;
		IndexFormat format = IndexFormat::Uint16;
	} boundIndices;

	for (const Draw& draw : pass.draws) {
		PipelineData& data = pipelines[draw.pipeline.index - 1];
		WGPURenderPipeline next = renderPipeline(data, draw.indexBuffer ? draw.indexFormat : IndexFormat::Uint16);
		if (next != boundPipeline) {
			wgpuRenderPassEncoderSetPipeline(encoder, next);
			boundPipeline = next;
		}

		if (!previous || draw.sharedBlock.buffer != previous->sharedBlock.buffer ||
			draw.drawBlock.buffer != previous->drawBlock.buffer ||
			draw.sharedBlock.offset != previous->sharedBlock.offset ||
			draw.drawBlock.offset != previous->drawBlock.offset) {
			const Buffer sharedBuffer = draw.sharedBlock.buffer ? draw.sharedBlock.buffer : fallbackUniform;
			const Buffer drawBuffer = draw.drawBlock.buffer ? draw.drawBlock.buffer : fallbackUniform;
			const uint32_t offsets[uniformBlockCount] = {draw.sharedBlock.offset, draw.drawBlock.offset};
			wgpuRenderPassEncoderSetBindGroup(
				encoder, 0, uniformGroup(sharedBuffer, drawBuffer), uniformBlockCount, offsets
			);
		}

		if (!previous || data.layout != boundLayout || !std::ranges::equal(draw.textures, previous->textures)) {
			wgpuRenderPassEncoderSetBindGroup(encoder, 1, textureGroup(data, draw.textures), 0, nullptr);
			boundLayout = data.layout;
		}

		if (draw.stencilReference != boundReference) {
			wgpuRenderPassEncoderSetStencilReference(encoder, draw.stencilReference);
			boundReference = draw.stencilReference;
		}

		if (draw.scissor != boundScissor) {
			Rect scissor = {0, 0, target.targetDesc.width, target.targetDesc.height};
			if (draw.scissor.width != 0 && draw.scissor.height != 0) {
				int32_t left = std::clamp(draw.scissor.x, 0, static_cast<int32_t>(target.targetDesc.width));
				int32_t top = std::clamp(draw.scissor.y, 0, static_cast<int32_t>(target.targetDesc.height));
				int64_t right = std::clamp<int64_t>(
					static_cast<int64_t>(draw.scissor.x) + draw.scissor.width,
					left,
					static_cast<int64_t>(target.targetDesc.width)
				);
				int64_t bottom = std::clamp<int64_t>(
					static_cast<int64_t>(draw.scissor.y) + draw.scissor.height,
					top,
					static_cast<int64_t>(target.targetDesc.height)
				);
				scissor = {left, top, static_cast<uint32_t>(right - left), static_cast<uint32_t>(bottom - top)};
			}
			wgpuRenderPassEncoderSetScissorRect(encoder, scissor.x, scissor.y, scissor.width, scissor.height);
			boundScissor = draw.scissor;
		}

		for (uint32_t stream = 0; stream < maxStreams; stream++) {
			const Buffer vertices = draw.vertexBuffers[stream];
			const uint32_t offset = draw.vertexOffsets[stream];
			if (vertices && (!previous || vertices != previous->vertexBuffers[stream] ||
							 offset != previous->vertexOffsets[stream])) {
				wgpuRenderPassEncoderSetVertexBuffer(
					encoder, stream, buffers[vertices.index].buffer, offset, WGPU_WHOLE_SIZE
				);
			}
		}
		if (draw.indexBuffer) {
			if (draw.indexBuffer != boundIndices.buffer || draw.indexOffset != boundIndices.offset ||
				draw.indexFormat != boundIndices.format) {
				wgpuRenderPassEncoderSetIndexBuffer(
					encoder,
					buffers[draw.indexBuffer.index].buffer,
					toFormat(draw.indexFormat),
					draw.indexOffset,
					WGPU_WHOLE_SIZE
				);
				boundIndices = {draw.indexBuffer, draw.indexOffset, draw.indexFormat};
			}
			wgpuRenderPassEncoderDrawIndexed(encoder, draw.count, draw.instances, 0, 0, 0);
		}
		else {
			wgpuRenderPassEncoderDraw(encoder, draw.count, draw.instances, 0, 0);
		}
		previous = &draw;
	}

	wgpuRenderPassEncoderEnd(encoder);
	wgpuRenderPassEncoderRelease(encoder);
}

void WebGpuDevice::endFrame()
{
	for (const std::vector<Chunk>& usage : chunks) {
		for (const Chunk& chunk : usage) {
			if (chunk.used) {
				const BufferData& data = buffers[chunk.buffer.index];
				const uint32_t size = (chunk.used + bufferAlignment - 1) / bufferAlignment * bufferAlignment;
				wgpuQueueWriteBuffer(queue, data.buffer, 0, data.mapped.get(), size);
			}
		}
	}

	submit(std::exchange(frame, nullptr));
	for (const Retired& item : retired) {
		release(item);
	}
	retired.clear();
	check();
}

void WebGpuDevice::read(Target, std::span<std::byte>)
{
	throw std::runtime_error("WebGPU cannot read a target without waiting for the browser");
}

void WebGpuDevice::setOverlays(Swapchain swapchain, std::span<const Overlay> overlays)
{
	swapchains[swapchain.index].overlays.assign(overlays.begin(), overlays.end());
}

void WebGpuDevice::present(Swapchain swapchain, Target target)
{
	SwapchainData& data = swapchains[swapchain.index];
	const TargetData& source = targets[target.index];

	struct Layer
	{
		const TargetData* target;
		int32_t x;
		int32_t y;
	};
	std::vector<Layer> layers = {{&source, 0, 0}};
	for (const Overlay& overlay : data.overlays) {
		if (overlay.target) {
			layers.push_back({&targets[overlay.target.index], overlay.x, overlay.y});
		}
	}

	WGPUSurfaceTexture surfaceTexture = WGPU_SURFACE_TEXTURE_INIT;
	wgpuSurfaceGetCurrentTexture(data.surface, &surfaceTexture);
	if (!surfaceTexture.texture) {
		return;
	}
	const uint32_t width = wgpuTextureGetWidth(surfaceTexture.texture);
	const uint32_t height = wgpuTextureGetHeight(surfaceTexture.texture);

	const uint32_t count = static_cast<uint32_t>(layers.size());
	if (count > blitCapacity) {
		retire({.buffer = blitRegions});
		blitRegions = allocateBuffer(
			static_cast<uint64_t>(count) * uniformAlignment, WGPUBufferUsage_Uniform | WGPUBufferUsage_CopyDst, {}
		);
		blitCapacity = count;
	}
	std::vector<std::byte> regions(static_cast<size_t>(count) * uniformAlignment);
	for (uint32_t i = 0; i < count; i++) {
		const Layer& layer = layers[i];
		const Region region =
			count == 1 ? Region{0, 0, width, height}
					   : Region{layer.x, layer.y, layer.target->targetDesc.width, layer.target->targetDesc.height};
		std::memcpy(regions.data() + static_cast<size_t>(i) * uniformAlignment, &region, sizeof(region));
	}
	wgpuQueueWriteBuffer(queue, blitRegions, 0, regions.data(), regions.size());

	WGPUCommandEncoder commands = wgpuDeviceCreateCommandEncoder(device, nullptr);
	for (const Layer& layer : layers) {
		resolve(commands, *layer.target);
	}

	const CopyData& blit = blits[data.format];
	WGPUTextureView view = wgpuTextureCreateView(surfaceTexture.texture, nullptr);
	WGPURenderPassColorAttachment color = WGPU_RENDER_PASS_COLOR_ATTACHMENT_INIT;
	color.view = view;
	color.loadOp = WGPULoadOp_Clear;
	color.storeOp = WGPUStoreOp_Store;
	color.clearValue = {0.0, 0.0, 0.0, 0.0};
	WGPURenderPassDescriptor passInfo = WGPU_RENDER_PASS_DESCRIPTOR_INIT;
	passInfo.colorAttachmentCount = 1;
	passInfo.colorAttachments = &color;
	WGPURenderPassEncoder encoder = wgpuCommandEncoderBeginRenderPass(commands, &passInfo);
	wgpuRenderPassEncoderSetPipeline(encoder, blit.pipeline);

	for (uint32_t i = 0; i < count; i++) {
		const Layer& layer = layers[i];
		if (count > 1) {
			const int32_t clippedWidth =
				std::min(static_cast<int32_t>(layer.target->targetDesc.width), static_cast<int32_t>(width) - layer.x);
			const int32_t clippedHeight =
				std::min(static_cast<int32_t>(layer.target->targetDesc.height), static_cast<int32_t>(height) - layer.y);
			if (clippedWidth <= 0 || clippedHeight <= 0) {
				continue;
			}
			wgpuRenderPassEncoderSetScissorRect(encoder, layer.x, layer.y, clippedWidth, clippedHeight);
		}

		WGPUBindGroupEntry entries[2] = {WGPU_BIND_GROUP_ENTRY_INIT, WGPU_BIND_GROUP_ENTRY_INIT};
		entries[0].binding = 0;
		entries[0].textureView = layer.target->colorView;
		entries[1].binding = 1;
		entries[1].buffer = blitRegions;
		entries[1].offset = static_cast<uint64_t>(i) * uniformAlignment;
		entries[1].size = sizeof(Region);
		WGPUBindGroupDescriptor groupInfo = WGPU_BIND_GROUP_DESCRIPTOR_INIT;
		groupInfo.layout = blit.layout;
		groupInfo.entryCount = 2;
		groupInfo.entries = entries;
		WGPUBindGroup group = wgpuDeviceCreateBindGroup(device, &groupInfo);
		wgpuRenderPassEncoderSetBindGroup(encoder, 0, group, 0, nullptr);
		wgpuRenderPassEncoderDraw(encoder, 3, 1, 0, 0);
		wgpuBindGroupRelease(group);
	}

	wgpuRenderPassEncoderEnd(encoder);
	wgpuRenderPassEncoderRelease(encoder);
	submit(commands);
	wgpuTextureViewRelease(view);
	wgpuTextureRelease(surfaceTexture.texture);
	check();
}

} // namespace RBX::Gpu
