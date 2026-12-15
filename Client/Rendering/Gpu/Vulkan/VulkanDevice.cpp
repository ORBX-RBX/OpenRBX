#include "VulkanDevice.h"

#include <algorithm>
#include <bit>
#include <cstring>
#include <format>
#include <ranges>
#include <stdexcept>

namespace RBX::Gpu {

namespace {

constexpr uint32_t initialChunkSize[bufferUsageCount] = {1u << 20, 1u << 18, 1u << 18};
constexpr uint32_t vertexAlignment = 4;
constexpr uint32_t stencilMask = 0xff;
constexpr float nonMipmappedMaxLod = 0.25f;
constexpr uint32_t uniformSetsPerPool = 32;
constexpr uint32_t textureSetsPerPool = 512;
constexpr VmaAllocationCreateFlags hostWrite =
	VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT | VMA_ALLOCATION_CREATE_MAPPED_BIT;
constexpr VmaAllocationCreateFlags hostRead =
	VMA_ALLOCATION_CREATE_HOST_ACCESS_RANDOM_BIT | VMA_ALLOCATION_CREATE_MAPPED_BIT;
constexpr uint32_t uniformBlockCount = 2;

void check(VkResult result, const char* call)
{
	if (result != VK_SUCCESS) {
		throw std::runtime_error(std::format("{} failed, VkResult = {}", call, static_cast<int>(result)));
	}
}

int rank(VkPhysicalDeviceType type)
{
	switch (type) {
	case VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU:
		return 4;
	case VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU:
		return 3;
	case VK_PHYSICAL_DEVICE_TYPE_VIRTUAL_GPU:
		return 2;
	case VK_PHYSICAL_DEVICE_TYPE_CPU:
		return 1;
	default:
		return 0;
	}
}

VkFormat toFormat(Format format)
{
	return format == Format::Rgb8 || format == Format::Rgba8 ? VK_FORMAT_R8G8B8A8_UNORM : VK_FORMAT_R8_UNORM;
}

uint32_t texelSize(Format format)
{
	return toFormat(format) == VK_FORMAT_R8G8B8A8_UNORM ? 4 : 1;
}

VkComponentMapping toMapping(Format format)
{
	switch (format) {
	case Format::Rgb8:
		return {VK_COMPONENT_SWIZZLE_R, VK_COMPONENT_SWIZZLE_G, VK_COMPONENT_SWIZZLE_B, VK_COMPONENT_SWIZZLE_ONE};
	case Format::Luminance8:
		return {VK_COMPONENT_SWIZZLE_R, VK_COMPONENT_SWIZZLE_R, VK_COMPONENT_SWIZZLE_R, VK_COMPONENT_SWIZZLE_ONE};
	case Format::Alpha8:
		return {VK_COMPONENT_SWIZZLE_ONE, VK_COMPONENT_SWIZZLE_ONE, VK_COMPONENT_SWIZZLE_ONE, VK_COMPONENT_SWIZZLE_R};
	default:
		return {};
	}
}

VkComponentMapping toAlphaMapping(VkComponentMapping mapping)
{
	const VkComponentSwizzle alpha = mapping.a == VK_COMPONENT_SWIZZLE_IDENTITY ? VK_COMPONENT_SWIZZLE_A : mapping.a;
	return {VK_COMPONENT_SWIZZLE_ONE, VK_COMPONENT_SWIZZLE_ONE, VK_COMPONENT_SWIZZLE_ONE, alpha};
}

VkFormat toFormat(AttributeFormat format)
{
	switch (format) {
	case AttributeFormat::Float1:
		return VK_FORMAT_R32_SFLOAT;
	case AttributeFormat::Float2:
		return VK_FORMAT_R32G32_SFLOAT;
	case AttributeFormat::Float3:
		return VK_FORMAT_R32G32B32_SFLOAT;
	case AttributeFormat::Unorm8x4:
		return VK_FORMAT_R8G8B8A8_UNORM;
	default:
		return VK_FORMAT_R32G32B32A32_SFLOAT;
	}
}

VkPrimitiveTopology toTopology(Topology topology)
{
	switch (topology) {
	case Topology::TriangleStrip:
		return VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP;
	case Topology::LineList:
		return VK_PRIMITIVE_TOPOLOGY_LINE_LIST;
	case Topology::LineStrip:
		return VK_PRIMITIVE_TOPOLOGY_LINE_STRIP;
	case Topology::PointList:
		return VK_PRIMITIVE_TOPOLOGY_POINT_LIST;
	default:
		return VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
	}
}

VkSamplerAddressMode toAddress(Address address)
{
	switch (address) {
	case Address::Mirror:
		return VK_SAMPLER_ADDRESS_MODE_MIRRORED_REPEAT;
	case Address::Clamp:
		return VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
	case Address::Border:
		return VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER;
	default:
		return VK_SAMPLER_ADDRESS_MODE_REPEAT;
	}
}

VkCompareOp toCompare(Compare compare)
{
	switch (compare) {
	case Compare::Never:
		return VK_COMPARE_OP_NEVER;
	case Compare::Less:
		return VK_COMPARE_OP_LESS;
	case Compare::Equal:
		return VK_COMPARE_OP_EQUAL;
	case Compare::LessEqual:
		return VK_COMPARE_OP_LESS_OR_EQUAL;
	case Compare::Greater:
		return VK_COMPARE_OP_GREATER;
	case Compare::NotEqual:
		return VK_COMPARE_OP_NOT_EQUAL;
	case Compare::GreaterEqual:
		return VK_COMPARE_OP_GREATER_OR_EQUAL;
	default:
		return VK_COMPARE_OP_ALWAYS;
	}
}

VkBorderColor toBorder(Border border)
{
	switch (border) {
	case Border::OpaqueBlack:
		return VK_BORDER_COLOR_FLOAT_OPAQUE_BLACK;
	case Border::OpaqueWhite:
		return VK_BORDER_COLOR_FLOAT_OPAQUE_WHITE;
	default:
		return VK_BORDER_COLOR_FLOAT_TRANSPARENT_BLACK;
	}
}

VkBlendFactor toFactor(BlendFactor factor)
{
	switch (factor) {
	case BlendFactor::One:
		return VK_BLEND_FACTOR_ONE;
	case BlendFactor::SourceAlpha:
		return VK_BLEND_FACTOR_SRC_ALPHA;
	case BlendFactor::InverseSourceAlpha:
		return VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
	case BlendFactor::SourceColor:
		return VK_BLEND_FACTOR_SRC_COLOR;
	case BlendFactor::InverseSourceColor:
		return VK_BLEND_FACTOR_ONE_MINUS_SRC_COLOR;
	case BlendFactor::DestinationColor:
		return VK_BLEND_FACTOR_DST_COLOR;
	case BlendFactor::InverseDestinationColor:
		return VK_BLEND_FACTOR_ONE_MINUS_DST_COLOR;
	case BlendFactor::DestinationAlpha:
		return VK_BLEND_FACTOR_DST_ALPHA;
	case BlendFactor::InverseDestinationAlpha:
		return VK_BLEND_FACTOR_ONE_MINUS_DST_ALPHA;
	default:
		return VK_BLEND_FACTOR_ZERO;
	}
}

VkStencilOp toOperation(StencilOperation operation)
{
	switch (operation) {
	case StencilOperation::IncrementWrap:
		return VK_STENCIL_OP_INCREMENT_AND_WRAP;
	case StencilOperation::DecrementWrap:
		return VK_STENCIL_OP_DECREMENT_AND_WRAP;
	case StencilOperation::Zero:
		return VK_STENCIL_OP_ZERO;
	case StencilOperation::Replace:
		return VK_STENCIL_OP_REPLACE;
	case StencilOperation::IncrementClamp:
		return VK_STENCIL_OP_INCREMENT_AND_CLAMP;
	case StencilOperation::DecrementClamp:
		return VK_STENCIL_OP_DECREMENT_AND_CLAMP;
	case StencilOperation::Invert:
		return VK_STENCIL_OP_INVERT;
	default:
		return VK_STENCIL_OP_KEEP;
	}
}

VkStencilOpState toStencil(const StencilFace& face, Compare compare)
{
	return {
		.failOp = toOperation(face.fail),
		.passOp = toOperation(face.pass),
		.depthFailOp = toOperation(face.depthFail),
		.compareOp = toCompare(compare),
		.compareMask = stencilMask,
		.writeMask = stencilMask,
	};
}

VkCullModeFlags toCull(Cull cull)
{
	switch (cull) {
	case Cull::Back:
		return VK_CULL_MODE_BACK_BIT;
	case Cull::Front:
		return VK_CULL_MODE_FRONT_BIT;
	default:
		return VK_CULL_MODE_NONE;
	}
}

VkBufferUsageFlags toUsage(BufferUsage usage)
{
	switch (usage) {
	case BufferUsage::Index:
		return VK_BUFFER_USAGE_INDEX_BUFFER_BIT;
	case BufferUsage::Uniform:
		return VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT;
	default:
		return VK_BUFFER_USAGE_VERTEX_BUFFER_BIT;
	}
}

struct LayoutUse
{
	VkPipelineStageFlags stages;
	VkAccessFlags access;
};

LayoutUse toUse(VkImageLayout layout)
{
	switch (layout) {
	case VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL:
		return {VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT};
	case VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL:
		return {VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_READ_BIT};
	case VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL:
		return {VK_PIPELINE_STAGE_VERTEX_SHADER_BIT | VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, VK_ACCESS_SHADER_READ_BIT};
	case VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL:
		return {
			VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
			VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
		};
	case VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL:
		return {
			VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT,
			VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
		};
	case VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL:
		return {
			VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT |
				VK_PIPELINE_STAGE_VERTEX_SHADER_BIT | VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
			VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT |
				VK_ACCESS_SHADER_READ_BIT,
		};
	case VK_IMAGE_LAYOUT_PRESENT_SRC_KHR:
		return {VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, 0};
	default:
		return {VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, 0};
	}
}

void transition(
	VkCommandBuffer commands,
	VkImage image,
	VkImageAspectFlags aspect,
	VkImageLayout from,
	LayoutUse source,
	VkImageLayout to
)
{
	const LayoutUse destination = toUse(to);
	VkImageMemoryBarrier barrier = {
		.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
		.srcAccessMask = source.access,
		.dstAccessMask = destination.access,
		.oldLayout = from,
		.newLayout = to,
		.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
		.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
		.image = image,
		.subresourceRange = {aspect, 0, VK_REMAINING_MIP_LEVELS, 0, VK_REMAINING_ARRAY_LAYERS},
	};
	vkCmdPipelineBarrier(commands, source.stages, destination.stages, 0, 0, nullptr, 0, nullptr, 1, &barrier);
}

void transition(
	VkCommandBuffer commands, VkImage image, VkImageAspectFlags aspect, VkImageLayout from, VkImageLayout to
)
{
	transition(commands, image, aspect, from, toUse(from), to);
}

void prepareCopy(VkCommandBuffer commands, const TargetData& target)
{
	const VkImageLayout attachment = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
	if (target.targetDesc.samples == 1) {
		transition(
			commands, target.color.image, VK_IMAGE_ASPECT_COLOR_BIT, attachment, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL
		);
		return;
	}

	transition(
		commands, target.multisample.image, VK_IMAGE_ASPECT_COLOR_BIT, attachment, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL
	);
	transition(
		commands, target.color.image, VK_IMAGE_ASPECT_COLOR_BIT, attachment, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL
	);
	const VkImageResolve region = {
		.srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1},
		.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1},
		.extent = {target.targetDesc.width, target.targetDesc.height, 1},
	};
	vkCmdResolveImage(
		commands,
		target.multisample.image,
		VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
		target.color.image,
		VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
		1,
		&region
	);
	transition(
		commands, target.multisample.image, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, attachment
	);
	transition(
		commands,
		target.color.image,
		VK_IMAGE_ASPECT_COLOR_BIT,
		VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
		VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL
	);
}

bool hasExtension(VkPhysicalDevice physicalDevice, const char* name)
{
	uint32_t count = 0;
	check(
		vkEnumerateDeviceExtensionProperties(physicalDevice, nullptr, &count, nullptr),
		"vkEnumerateDeviceExtensionProperties"
	);
	std::vector<VkExtensionProperties> extensions(count);
	check(
		vkEnumerateDeviceExtensionProperties(physicalDevice, nullptr, &count, extensions.data()),
		"vkEnumerateDeviceExtensionProperties"
	);
	return std::ranges::any_of(extensions, [name](const VkExtensionProperties& extension) {
		return std::strcmp(extension.extensionName, name) == 0;
	});
}

size_t combine(size_t hash, size_t value)
{
	return hash * 31 + value;
}

} // namespace

size_t TextureKeyHash::operator()(const TextureKey& key) const
{
	size_t hash = 0;
	for (uint32_t i = 0; i < maxTextures; i++) {
		hash = combine(hash, key.textures[i]);
		hash = combine(hash, std::hash<VkSampler>()(key.samplers[i]));
	}
	return hash;
}

size_t SamplerHash::operator()(const SamplerDesc& samplerDesc) const
{
	size_t hash = 0;
	hash = combine(hash, static_cast<size_t>(samplerDesc.minify));
	hash = combine(hash, static_cast<size_t>(samplerDesc.magnify));
	hash = combine(hash, static_cast<size_t>(samplerDesc.mip));
	hash = combine(hash, static_cast<size_t>(samplerDesc.addressU));
	hash = combine(hash, static_cast<size_t>(samplerDesc.addressV));
	hash = combine(hash, static_cast<size_t>(samplerDesc.border));
	hash = combine(hash, std::hash<float>()(samplerDesc.anisotropy));
	return combine(hash, std::hash<float>()(samplerDesc.lodBias));
}

std::unique_ptr<Device> createDevice(const DeviceDesc& deviceDesc)
{
	return std::make_unique<VulkanDevice>(deviceDesc);
}

VulkanDevice::VulkanDevice(const DeviceDesc& deviceDesc) : presentation(!deviceDesc.presentationExtensions.empty())
{
	volkInitializeCustom(reinterpret_cast<PFN_vkGetInstanceProcAddr>(deviceDesc.driver));

	try {
		VkApplicationInfo applicationInfo = {
			.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO, .apiVersion = VK_API_VERSION_1_1
		};
		VkInstanceCreateInfo instanceInfo = {
			.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO,
			.pApplicationInfo = &applicationInfo,
			.enabledExtensionCount = static_cast<uint32_t>(deviceDesc.presentationExtensions.size()),
			.ppEnabledExtensionNames = deviceDesc.presentationExtensions.data(),
		};
		check(vkCreateInstance(&instanceInfo, nullptr, &instance), "vkCreateInstance");
		volkLoadInstanceOnly(instance);

		selectPhysicalDevice();
		describeAdapter();
		createLogicalDevice();
		createLayouts();

		std::byte zero[sharedBlockSize] = {};
		fallbackUniform = createBuffer(BufferUsage::Uniform, zero);
		const std::byte white[4] = {std::byte(255), std::byte(255), std::byte(255), std::byte(255)};
		fallbackTexture = createTexture({.width = 1, .height = 1}, white);
	}
	catch (...) {
		cleanup();
		throw;
	}
}

VulkanDevice::~VulkanDevice()
{
	cleanup();
}

void VulkanDevice::cleanup()
{
	if (device) {
		vkDeviceWaitIdle(device);
		for (Slot& slot : slots) {
			for (const Retired& retired : slot.retired) {
				release(retired);
			}
			vkDestroyFence(device, slot.fence, nullptr);
			vkDestroyCommandPool(device, slot.pool, nullptr);
		}
		for (const Retired& retired : staged) {
			release(retired);
		}
		vkDestroyCommandPool(device, uploadPool, nullptr);
		for (SwapchainData& swapchain : swapchains) {
			release(swapchain);
		}
		for (VkPipeline created : pipelines) {
			vkDestroyPipeline(device, created, nullptr);
		}
		for (VkShaderModule module : shaders) {
			vkDestroyShaderModule(device, module, nullptr);
		}
		for (const ImageData& texture : textures) {
			release({.image = texture.image, .view = texture.view, .allocation = texture.allocation});
		}
		for (const TargetData& target : targets) {
			vkDestroyFramebuffer(device, target.framebuffer, nullptr);
			for (const ImageData* image : {&target.color, &target.multisample, &target.depth}) {
				release({.image = image->image, .view = image->view, .allocation = image->allocation});
			}
		}
		for (const BufferData& buffer : buffers) {
			release({.buffer = buffer.buffer, .allocation = buffer.allocation});
		}
		for (VkSampler sampler : std::views::values(samplers)) {
			vkDestroySampler(device, sampler, nullptr);
		}
		for (VkRenderPass pass : std::views::values(renderPasses)) {
			vkDestroyRenderPass(device, pass, nullptr);
		}
		for (VkDescriptorPool pool : descriptorPools) {
			vkDestroyDescriptorPool(device, pool, nullptr);
		}
		vkDestroyPipelineLayout(device, pipelineLayout, nullptr);
		vkDestroyDescriptorSetLayout(device, textureLayout, nullptr);
		vkDestroyDescriptorSetLayout(device, uniformLayout, nullptr);
		vmaDestroyAllocator(allocator);
		vkDestroyDevice(device, nullptr);
	}
	if (instance) {
		vkDestroyInstance(instance, nullptr);
	}
}

void VulkanDevice::selectPhysicalDevice()
{
	uint32_t count = 0;
	check(vkEnumeratePhysicalDevices(instance, &count, nullptr), "vkEnumeratePhysicalDevices");
	std::vector<VkPhysicalDevice> candidates(count);
	check(vkEnumeratePhysicalDevices(instance, &count, candidates.data()), "vkEnumeratePhysicalDevices");

	int best = -1;
	for (VkPhysicalDevice candidate : candidates) {
		VkPhysicalDeviceProperties properties;
		vkGetPhysicalDeviceProperties(candidate, &properties);
		if (properties.apiVersion < VK_API_VERSION_1_1) {
			continue;
		}
		if (presentation && !hasExtension(candidate, VK_KHR_SWAPCHAIN_EXTENSION_NAME)) {
			continue;
		}

		uint32_t familyCount = 0;
		vkGetPhysicalDeviceQueueFamilyProperties(candidate, &familyCount, nullptr);
		std::vector<VkQueueFamilyProperties> families(familyCount);
		vkGetPhysicalDeviceQueueFamilyProperties(candidate, &familyCount, families.data());
		for (uint32_t family = 0; family < familyCount; family++) {
			if (families[family].queueFlags & VK_QUEUE_GRAPHICS_BIT) {
				if (rank(properties.deviceType) > best) {
					best = rank(properties.deviceType);
					physicalDevice = candidate;
					queueFamily = family;
					uniformAlignment = properties.limits.minUniformBufferOffsetAlignment;
					maxSamplerAnisotropy = properties.limits.maxSamplerAnisotropy;
					maxImageDimension2D = properties.limits.maxImageDimension2D;
					supportedSampleCounts = properties.limits.framebufferColorSampleCounts &
											properties.limits.framebufferDepthSampleCounts &
											properties.limits.framebufferStencilSampleCounts &
											properties.limits.sampledImageDepthSampleCounts &
											properties.limits.sampledImageStencilSampleCounts;
				}
				break;
			}
		}
	}
	if (!physicalDevice) {
		throw std::runtime_error(
			presentation ? "No Vulkan 1.1 device with a graphics queue and a swapchain"
						 : "No Vulkan 1.1 device with a graphics queue"
		);
	}

	for (VkFormat format : {VK_FORMAT_D24_UNORM_S8_UINT, VK_FORMAT_D32_SFLOAT_S8_UINT}) {
		VkFormatProperties properties;
		vkGetPhysicalDeviceFormatProperties(physicalDevice, format, &properties);
		const VkFormatFeatureFlags required =
			VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT;
		if ((properties.optimalTilingFeatures & required) == required) {
			depthFormat = format;
			break;
		}
	}
	if (depthFormat == VK_FORMAT_UNDEFINED) {
		throw std::runtime_error("No Vulkan depth and stencil format");
	}
}

void VulkanDevice::describeAdapter()
{
	VkPhysicalDeviceProperties properties;
	vkGetPhysicalDeviceProperties(physicalDevice, &properties);
	description.vendor = std::format("{:#06x}", properties.vendorID);
	description.renderer = properties.deviceName;
	description.version = std::format(
		"{}.{}.{}",
		VK_API_VERSION_MAJOR(properties.apiVersion),
		VK_API_VERSION_MINOR(properties.apiVersion),
		VK_API_VERSION_PATCH(properties.apiVersion)
	);
	description.driverVersion = std::format("{:#x}", properties.driverVersion);

	if (hasExtension(physicalDevice, VK_KHR_DRIVER_PROPERTIES_EXTENSION_NAME)) {
		VkPhysicalDeviceDriverProperties driver = {.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DRIVER_PROPERTIES};
		VkPhysicalDeviceProperties2 extended = {
			.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, .pNext = &driver
		};
		vkGetPhysicalDeviceProperties2(physicalDevice, &extended);
		description.vendor = driver.driverName;
		if (driver.driverInfo[0] != '\0') {
			description.driverVersion = driver.driverInfo;
		}
	}

	VkPhysicalDeviceMemoryProperties memory;
	vkGetPhysicalDeviceMemoryProperties(physicalDevice, &memory);
	for (uint32_t i = 0; i < memory.memoryHeapCount; i++) {
		if (memory.memoryHeaps[i].flags & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT) {
			description.videoMemory = std::max(description.videoMemory, memory.memoryHeaps[i].size);
		}
	}
}

void VulkanDevice::createLogicalDevice()
{
	VkPhysicalDeviceFeatures supported;
	vkGetPhysicalDeviceFeatures(physicalDevice, &supported);
	VkPhysicalDeviceFeatures features = {
		.largePoints = supported.largePoints,
		.samplerAnisotropy = supported.samplerAnisotropy,
	};
	if (!supported.samplerAnisotropy) {
		maxSamplerAnisotropy = 1.0f;
	}

	float priority = 1.0f;
	VkDeviceQueueCreateInfo queueInfo = {
		.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO,
		.queueFamilyIndex = queueFamily,
		.queueCount = 1,
		.pQueuePriorities = &priority,
	};
	std::vector<const char*> extensions;
	if (presentation) {
		extensions.push_back(VK_KHR_SWAPCHAIN_EXTENSION_NAME);
	}

	VkPhysicalDeviceLineRasterizationFeaturesKHR lines = {
		.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_LINE_RASTERIZATION_FEATURES_KHR
	};
	for (const char* extension : {VK_KHR_LINE_RASTERIZATION_EXTENSION_NAME, VK_EXT_LINE_RASTERIZATION_EXTENSION_NAME}) {
		if (hasExtension(physicalDevice, extension)) {
			VkPhysicalDeviceFeatures2 query = {.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, .pNext = &lines};
			vkGetPhysicalDeviceFeatures2(physicalDevice, &query);
			rectangularLines = lines.rectangularLines;
			bresenhamLines = lines.bresenhamLines;
			if (rectangularLines || bresenhamLines) {
				extensions.push_back(extension);
			}
			break;
		}
	}
	lines = {
		.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_LINE_RASTERIZATION_FEATURES_KHR,
		.rectangularLines = rectangularLines,
		.bresenhamLines = bresenhamLines,
	};

	VkDeviceCreateInfo deviceInfo = {
		.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO,
		.pNext = rectangularLines || bresenhamLines ? &lines : nullptr,
		.queueCreateInfoCount = 1,
		.pQueueCreateInfos = &queueInfo,
		.enabledExtensionCount = static_cast<uint32_t>(extensions.size()),
		.ppEnabledExtensionNames = extensions.data(),
		.pEnabledFeatures = &features,
	};
	check(vkCreateDevice(physicalDevice, &deviceInfo, nullptr, &device), "vkCreateDevice");
	volkLoadDevice(device);
	vkGetDeviceQueue(device, queueFamily, 0, &queue);

	const VmaVulkanFunctions functions = {
		.vkGetInstanceProcAddr = vkGetInstanceProcAddr,
		.vkGetDeviceProcAddr = vkGetDeviceProcAddr,
	};
	VmaAllocatorCreateInfo allocatorInfo = {
		.physicalDevice = physicalDevice,
		.device = device,
		.pVulkanFunctions = &functions,
		.instance = instance,
		.vulkanApiVersion = VK_API_VERSION_1_1,
	};
	check(vmaCreateAllocator(&allocatorInfo, &allocator), "vmaCreateAllocator");

	VkCommandPoolCreateInfo poolInfo = {
		.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO,
		.queueFamilyIndex = queueFamily,
	};
	check(vkCreateCommandPool(device, &poolInfo, nullptr, &uploadPool), "vkCreateCommandPool");

	for (Slot& slot : slots) {
		check(vkCreateCommandPool(device, &poolInfo, nullptr, &slot.pool), "vkCreateCommandPool");
		VkCommandBufferAllocateInfo commandInfo = {
			.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,
			.commandPool = slot.pool,
			.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY,
			.commandBufferCount = 1,
		};
		check(vkAllocateCommandBuffers(device, &commandInfo, &slot.commands), "vkAllocateCommandBuffers");
		VkFenceCreateInfo fenceInfo = {.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
		check(vkCreateFence(device, &fenceInfo, nullptr, &slot.fence), "vkCreateFence");
	}
}

void VulkanDevice::createLayouts()
{
	const VkShaderStageFlags stages = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
	const VkDescriptorSetLayoutBinding uniformBindings[uniformBlockCount] = {
		{0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, 1, stages, nullptr},
		{1, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, 1, stages, nullptr},
	};
	VkDescriptorSetLayoutBinding textureBindings[maxTextures];
	for (uint32_t i = 0; i < maxTextures; i++) {
		textureBindings[i] = {i, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, stages, nullptr};
	}

	VkDescriptorSetLayoutCreateInfo layoutInfo = {
		.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,
		.bindingCount = uniformBlockCount,
		.pBindings = uniformBindings,
	};
	check(vkCreateDescriptorSetLayout(device, &layoutInfo, nullptr, &uniformLayout), "vkCreateDescriptorSetLayout");
	layoutInfo.bindingCount = maxTextures;
	layoutInfo.pBindings = textureBindings;
	check(vkCreateDescriptorSetLayout(device, &layoutInfo, nullptr, &textureLayout), "vkCreateDescriptorSetLayout");

	const VkDescriptorSetLayout layouts[2] = {uniformLayout, textureLayout};
	VkPipelineLayoutCreateInfo pipelineLayoutInfo = {
		.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO,
		.setLayoutCount = 2,
		.pSetLayouts = layouts,
	};
	check(vkCreatePipelineLayout(device, &pipelineLayoutInfo, nullptr, &pipelineLayout), "vkCreatePipelineLayout");
}

BufferData VulkanDevice::allocateBuffer(VkDeviceSize size, VkBufferUsageFlags usage, VmaAllocationCreateFlags flags)
{
	VkBufferCreateInfo bufferInfo = {.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .size = size, .usage = usage};
	VmaAllocationCreateInfo allocationCreateInfo = {.flags = flags, .usage = VMA_MEMORY_USAGE_AUTO};

	BufferData data;
	VmaAllocationInfo allocationInfo;
	check(
		vmaCreateBuffer(allocator, &bufferInfo, &allocationCreateInfo, &data.buffer, &data.allocation, &allocationInfo),
		"vmaCreateBuffer"
	);
	data.mapped = static_cast<std::byte*>(allocationInfo.pMappedData);
	data.uniform = usage & VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT;
	return data;
}

ImageData VulkanDevice::allocateImage(
	const VkImageCreateInfo& imageInfo, VkImageViewType type, VkImageAspectFlags aspect, VkComponentMapping mapping
)
{
	ImageData data = {.format = imageInfo.format, .mapping = mapping, .levels = imageInfo.mipLevels};
	VmaAllocationCreateInfo allocationCreateInfo = {.usage = VMA_MEMORY_USAGE_AUTO};
	check(
		vmaCreateImage(allocator, &imageInfo, &allocationCreateInfo, &data.image, &data.allocation, nullptr),
		"vmaCreateImage"
	);

	VkImageViewCreateInfo viewInfo = {
		.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
		.image = data.image,
		.viewType = type,
		.format = imageInfo.format,
		.components = mapping,
		.subresourceRange = {aspect, 0, imageInfo.mipLevels, 0, imageInfo.arrayLayers},
	};
	check(vkCreateImageView(device, &viewInfo, nullptr, &data.view), "vkCreateImageView");
	return data;
}

BufferData VulkanDevice::stage(std::span<const std::byte> data)
{
	BufferData staging = allocateBuffer(data.size(), VK_BUFFER_USAGE_TRANSFER_SRC_BIT, hostWrite);
	std::memcpy(staging.mapped, data.data(), data.size());
	check(vmaFlushAllocation(allocator, staging.allocation, 0, VK_WHOLE_SIZE), "vmaFlushAllocation");
	staged.push_back({.buffer = staging.buffer, .allocation = staging.allocation});
	return staging;
}

VkCommandBuffer VulkanDevice::uploadCommands()
{
	if (!upload) {
		VkCommandBufferAllocateInfo commandInfo = {
			.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,
			.commandPool = uploadPool,
			.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY,
			.commandBufferCount = 1,
		};
		check(vkAllocateCommandBuffers(device, &commandInfo, &upload), "vkAllocateCommandBuffers");
		VkCommandBufferBeginInfo beginInfo = {
			.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
			.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT,
		};
		check(vkBeginCommandBuffer(upload, &beginInfo), "vkBeginCommandBuffer");
	}
	return upload;
}

void VulkanDevice::submit(VkCommandBuffer frameCommands, VkFence fence)
{
	VkCommandBuffer commands[2];
	uint32_t count = 0;
	if (upload) {
		check(vkEndCommandBuffer(upload), "vkEndCommandBuffer");
		commands[count++] = upload;
		staged.push_back({.commands = upload});
		upload = VK_NULL_HANDLE;
	}
	if (frameCommands) {
		commands[count++] = frameCommands;
	}

	Slot& slot = slots[current];
	slot.retired.insert(slot.retired.end(), staged.begin(), staged.end());
	staged.clear();

	VkSubmitInfo submitInfo = {
		.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO,
		.commandBufferCount = count,
		.pCommandBuffers = commands,
	};
	check(vkQueueSubmit(queue, 1, &submitInfo, fence), "vkQueueSubmit");
}

void VulkanDevice::wait(Slot& slot)
{
	if (slot.submitted) {
		check(vkWaitForFences(device, 1, &slot.fence, VK_TRUE, UINT64_MAX), "vkWaitForFences");
		check(vkResetFences(device, 1, &slot.fence), "vkResetFences");
		slot.submitted = false;
	}
	if (!slot.retired.empty()) {
		for (SwapchainData& swapchain : swapchains) {
			if (swapchain.frame <= slot.frame) {
				wait(swapchain);
			}
		}
	}
	for (const Retired& retired : slot.retired) {
		release(retired);
	}
	slot.retired.clear();
}

void VulkanDevice::wait(SwapchainData& swapchain)
{
	if (swapchain.submitted) {
		check(vkWaitForFences(device, 1, &swapchain.fence, VK_TRUE, UINT64_MAX), "vkWaitForFences");
		check(vkResetFences(device, 1, &swapchain.fence), "vkResetFences");
		swapchain.submitted = false;
	}
}

bool VulkanDevice::prepare(SwapchainData& swapchain, VkExtent2D fallback)
{
	VkSurfaceCapabilitiesKHR capabilities;
	check(
		vkGetPhysicalDeviceSurfaceCapabilitiesKHR(physicalDevice, swapchain.surface, &capabilities),
		"vkGetPhysicalDeviceSurfaceCapabilitiesKHR"
	);
	VkExtent2D extent = capabilities.currentExtent;
	if (extent.width == UINT32_MAX) {
		extent.width = std::clamp(fallback.width, capabilities.minImageExtent.width, capabilities.maxImageExtent.width);
		extent.height =
			std::clamp(fallback.height, capabilities.minImageExtent.height, capabilities.maxImageExtent.height);
	}
	if (extent.width == 0 || extent.height == 0) {
		return false;
	}
	if (!swapchain.stale && extent.width == swapchain.extent.width && extent.height == swapchain.extent.height) {
		return true;
	}
	if (!(capabilities.supportedUsageFlags & VK_IMAGE_USAGE_TRANSFER_DST_BIT)) {
		throw std::runtime_error("Surface images cannot be a blit destination");
	}

	uint32_t count = capabilities.minImageCount + 1;
	if (capabilities.maxImageCount) {
		count = std::min(count, capabilities.maxImageCount);
	}
	const bool identity = capabilities.supportedTransforms & VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR;
	const VkCompositeAlphaFlagsKHR alphaModes = capabilities.supportedCompositeAlpha;
	const VkCompositeAlphaFlagBitsKHR compositeAlpha =
		alphaModes & VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR
			? VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR
			: static_cast<VkCompositeAlphaFlagBitsKHR>(1u << std::countr_zero(alphaModes));

	if (swapchain.swapchain) {
		check(vkQueueWaitIdle(queue), "vkQueueWaitIdle");
	}
	wait(swapchain);
	VkSwapchainCreateInfoKHR swapchainInfo = {
		.sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR,
		.surface = swapchain.surface,
		.minImageCount = count,
		.imageFormat = swapchain.format.format,
		.imageColorSpace = swapchain.format.colorSpace,
		.imageExtent = extent,
		.imageArrayLayers = 1,
		.imageUsage = VK_IMAGE_USAGE_TRANSFER_DST_BIT,
		.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE,
		.preTransform = identity ? VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR : capabilities.currentTransform,
		.compositeAlpha = compositeAlpha,
		.presentMode = swapchain.mode,
		.clipped = VK_TRUE,
		.oldSwapchain = swapchain.swapchain,
	};
	VkSwapchainKHR created = VK_NULL_HANDLE;
	check(vkCreateSwapchainKHR(device, &swapchainInfo, nullptr, &created), "vkCreateSwapchainKHR");
	vkDestroySwapchainKHR(device, swapchain.swapchain, nullptr);
	swapchain.swapchain = created;
	swapchain.extent = extent;
	swapchain.stale = false;

	check(vkGetSwapchainImagesKHR(device, created, &count, nullptr), "vkGetSwapchainImagesKHR");
	swapchain.images.resize(count);
	check(vkGetSwapchainImagesKHR(device, created, &count, swapchain.images.data()), "vkGetSwapchainImagesKHR");

	for (VkSemaphore semaphore : swapchain.copied) {
		vkDestroySemaphore(device, semaphore, nullptr);
	}
	swapchain.copied.assign(count, VK_NULL_HANDLE);
	VkSemaphoreCreateInfo semaphoreInfo = {.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
	for (VkSemaphore& semaphore : swapchain.copied) {
		check(vkCreateSemaphore(device, &semaphoreInfo, nullptr, &semaphore), "vkCreateSemaphore");
	}
	return true;
}

void VulkanDevice::release(SwapchainData& swapchain)
{
	vkDestroySwapchainKHR(device, swapchain.swapchain, nullptr);
	for (VkSemaphore semaphore : swapchain.copied) {
		vkDestroySemaphore(device, semaphore, nullptr);
	}
	vkDestroySemaphore(device, swapchain.acquired, nullptr);
	vkDestroyFence(device, swapchain.fence, nullptr);
	vkDestroyCommandPool(device, swapchain.pool, nullptr);
}

void VulkanDevice::release(const Retired& retired)
{
	if (retired.view) {
		vkDestroyImageView(device, retired.view, nullptr);
	}
	if (retired.image) {
		vmaDestroyImage(allocator, retired.image, retired.allocation);
	}
	if (retired.buffer) {
		vmaDestroyBuffer(allocator, retired.buffer, retired.allocation);
	}
	if (retired.framebuffer) {
		vkDestroyFramebuffer(device, retired.framebuffer, nullptr);
	}
	if (retired.commands) {
		vkFreeCommandBuffers(device, uploadPool, 1, &retired.commands);
	}
	if (retired.set) {
		vkFreeDescriptorSets(device, retired.pool, 1, &retired.set);
	}
}

void VulkanDevice::retire(const Retired& retired)
{
	(upload ? staged : slots[current].retired).push_back(retired);
}

Buffer VulkanDevice::createBuffer(BufferUsage usage, std::span<const std::byte> data)
{
	const VkDeviceSize size = data.size() + (usage == BufferUsage::Uniform ? sharedBlockSize : 0);
	BufferData buffer = allocateBuffer(size, toUsage(usage) | VK_BUFFER_USAGE_TRANSFER_DST_BIT, 0);
	BufferData staging = stage(data);
	VkCommandBuffer commands = uploadCommands();
	VkBufferCopy region = {.size = data.size()};
	vkCmdCopyBuffer(commands, staging.buffer, buffer.buffer, 1, &region);

	VkAccessFlags access = VK_ACCESS_VERTEX_ATTRIBUTE_READ_BIT | VK_ACCESS_INDEX_READ_BIT;
	VkPipelineStageFlags readers = VK_PIPELINE_STAGE_VERTEX_INPUT_BIT;
	if (usage == BufferUsage::Uniform) {
		access = VK_ACCESS_UNIFORM_READ_BIT;
		readers = VK_PIPELINE_STAGE_VERTEX_SHADER_BIT | VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
	}
	VkBufferMemoryBarrier barrier = {
		.sType = VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER,
		.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
		.dstAccessMask = access,
		.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
		.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
		.buffer = buffer.buffer,
		.size = VK_WHOLE_SIZE,
	};
	vkCmdPipelineBarrier(commands, VK_PIPELINE_STAGE_TRANSFER_BIT, readers, 0, 0, nullptr, 1, &barrier, 0, nullptr);
	return {buffers.insert(buffer)};
}

Texture VulkanDevice::createTexture(const TextureDesc& textureDesc, std::span<const std::byte> pixels)
{
	if (textureDesc.width == 0 || textureDesc.height == 0 || textureDesc.width > maxImageDimension2D ||
		textureDesc.height > maxImageDimension2D || textureDesc.levels == 0 ||
		textureDesc.levels > static_cast<uint32_t>(std::bit_width(std::max(textureDesc.width, textureDesc.height)))) {
		throw std::invalid_argument("Texture size is not supported");
	}

	const uint32_t layers = textureDesc.cube ? 6 : 1;
	VkImageCreateInfo imageInfo = {
		.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,
		.flags = textureDesc.cube ? VK_IMAGE_CREATE_CUBE_COMPATIBLE_BIT : 0u,
		.imageType = VK_IMAGE_TYPE_2D,
		.format = toFormat(textureDesc.format),
		.extent = {textureDesc.width, textureDesc.height, 1},
		.mipLevels = textureDesc.levels,
		.arrayLayers = layers,
		.samples = VK_SAMPLE_COUNT_1_BIT,
		.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT,
	};
	std::vector<VkBufferImageCopy> regions;
	VkDeviceSize offset = 0;
	for (uint32_t layer = 0; layer < layers; layer++) {
		for (uint32_t level = 0; level < textureDesc.levels; level++) {
			const uint32_t width = std::max(1u, textureDesc.width >> level);
			const uint32_t height = std::max(1u, textureDesc.height >> level);
			regions.push_back({
				.bufferOffset = offset,
				.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, level, layer, 1},
				.imageExtent = {width, height, 1},
			});
			offset += static_cast<VkDeviceSize>(width) * height * texelSize(textureDesc.format);
		}
	}
	if (pixels.size() != offset) {
		throw std::invalid_argument("Texture data size does not match the texture");
	}

	ImageData texture = allocateImage(
		imageInfo,
		textureDesc.cube ? VK_IMAGE_VIEW_TYPE_CUBE : VK_IMAGE_VIEW_TYPE_2D,
		VK_IMAGE_ASPECT_COLOR_BIT,
		toMapping(textureDesc.format)
	);

	BufferData staging = stage(pixels);

	VkCommandBuffer commands = uploadCommands();
	transition(
		commands,
		texture.image,
		VK_IMAGE_ASPECT_COLOR_BIT,
		VK_IMAGE_LAYOUT_UNDEFINED,
		VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL
	);
	vkCmdCopyBufferToImage(
		commands,
		staging.buffer,
		texture.image,
		VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
		static_cast<uint32_t>(regions.size()),
		regions.data()
	);
	transition(
		commands,
		texture.image,
		VK_IMAGE_ASPECT_COLOR_BIT,
		VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
		VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL
	);
	return {textures.insert(texture)};
}

Texture VulkanDevice::createAlphaTexture(Texture texture)
{
	const ImageData& source = textures[texture.index];
	const VkComponentMapping mapping = toAlphaMapping(source.mapping);
	VkImageViewCreateInfo viewInfo = {
		.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
		.image = source.image,
		.viewType = VK_IMAGE_VIEW_TYPE_2D,
		.format = source.format,
		.components = mapping,
		.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, source.levels, 0, 1},
	};
	ImageData view = {.format = source.format, .mapping = mapping, .levels = source.levels};
	check(vkCreateImageView(device, &viewInfo, nullptr, &view.view), "vkCreateImageView");
	return {textures.insert(view)};
}

Shader VulkanDevice::shader(std::span<const uint32_t> code)
{
	std::vector<uint32_t> key(code.begin(), code.end());
	if (auto entry = shaderCache.find(key); entry != shaderCache.end()) {
		return entry->second;
	}
	VkShaderModuleCreateInfo moduleInfo = {
		.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO,
		.codeSize = code.size_bytes(),
		.pCode = code.data(),
	};
	VkShaderModule module;
	check(vkCreateShaderModule(device, &moduleInfo, nullptr, &module), "vkCreateShaderModule");
	shaders.push_back(module);
	return shaderCache[std::move(key)] = {static_cast<uint32_t>(shaders.size())};
}

Target VulkanDevice::createTarget(const TargetDesc& targetDesc)
{
	if (targetDesc.width == 0 || targetDesc.height == 0 || targetDesc.width > maxImageDimension2D ||
		targetDesc.height > maxImageDimension2D) {
		throw std::invalid_argument("Target size is not supported");
	}

	const VkImageAspectFlags depthAspect = VK_IMAGE_ASPECT_DEPTH_BIT | VK_IMAGE_ASPECT_STENCIL_BIT;
	VkImageCreateInfo imageInfo = {
		.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,
		.imageType = VK_IMAGE_TYPE_2D,
		.format = VK_FORMAT_R8G8B8A8_UNORM,
		.extent = {targetDesc.width, targetDesc.height, 1},
		.mipLevels = 1,
		.arrayLayers = 1,
		.samples = VK_SAMPLE_COUNT_1_BIT,
		.usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT |
				 (targetDesc.samples > 1 ? VK_IMAGE_USAGE_TRANSFER_DST_BIT : 0u),
	};

	TargetData target = {.targetDesc = targetDesc};
	VkCommandBuffer commands = uploadCommands();
	target.color = allocateImage(imageInfo, VK_IMAGE_VIEW_TYPE_2D, VK_IMAGE_ASPECT_COLOR_BIT, {});
	transition(
		commands,
		target.color.image,
		VK_IMAGE_ASPECT_COLOR_BIT,
		VK_IMAGE_LAYOUT_UNDEFINED,
		VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL
	);

	imageInfo.samples = static_cast<VkSampleCountFlagBits>(targetDesc.samples);
	if (targetDesc.samples > 1) {
		imageInfo.usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
		target.multisample = allocateImage(imageInfo, VK_IMAGE_VIEW_TYPE_2D, VK_IMAGE_ASPECT_COLOR_BIT, {});
		transition(
			commands,
			target.multisample.image,
			VK_IMAGE_ASPECT_COLOR_BIT,
			VK_IMAGE_LAYOUT_UNDEFINED,
			VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL
		);
	}

	imageInfo.format = depthFormat;
	imageInfo.usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
	target.depth = allocateImage(imageInfo, VK_IMAGE_VIEW_TYPE_2D, depthAspect, {});
	transition(
		commands,
		target.depth.image,
		depthAspect,
		VK_IMAGE_LAYOUT_UNDEFINED,
		VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL
	);

	const VkImageView views[2] = {
		targetDesc.samples > 1 ? target.multisample.view : target.color.view,
		target.depth.view,
	};
	VkFramebufferCreateInfo framebufferInfo = {
		.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO,
		.renderPass = renderPass(targetDesc.samples, true, true, true, false),
		.attachmentCount = 2,
		.pAttachments = views,
		.width = targetDesc.width,
		.height = targetDesc.height,
		.layers = 1,
	};
	check(vkCreateFramebuffer(device, &framebufferInfo, nullptr, &target.framebuffer), "vkCreateFramebuffer");

	VkImageViewCreateInfo viewInfo = {
		.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
		.image = target.depth.image,
		.viewType = VK_IMAGE_VIEW_TYPE_2D,
		.format = depthFormat,
		.subresourceRange = {VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1, 0, 1},
	};
	ImageData sampled = {.layout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL};
	check(vkCreateImageView(device, &viewInfo, nullptr, &sampled.view), "vkCreateImageView");
	target.depthTexture = {textures.insert(sampled)};
	return {targets.insert(target)};
}

Texture VulkanDevice::depthTexture(Target target)
{
	return targets[target.index].depthTexture;
}

Swapchain VulkanDevice::createSwapchain(uint64_t surface)
{
	SwapchainData data = {.surface = std::bit_cast<VkSurfaceKHR>(surface)};
	VkBool32 supported = VK_FALSE;
	check(
		vkGetPhysicalDeviceSurfaceSupportKHR(physicalDevice, queueFamily, data.surface, &supported),
		"vkGetPhysicalDeviceSurfaceSupportKHR"
	);
	if (!supported) {
		throw std::runtime_error("Surface cannot be presented from the graphics queue");
	}

	uint32_t count = 0;
	check(
		vkGetPhysicalDeviceSurfaceFormatsKHR(physicalDevice, data.surface, &count, nullptr),
		"vkGetPhysicalDeviceSurfaceFormatsKHR"
	);
	std::vector<VkSurfaceFormatKHR> formats(count);
	check(
		vkGetPhysicalDeviceSurfaceFormatsKHR(physicalDevice, data.surface, &count, formats.data()),
		"vkGetPhysicalDeviceSurfaceFormatsKHR"
	);
	const auto format = std::ranges::find_if(formats, [this](const VkSurfaceFormatKHR& candidate) {
		if (candidate.format != VK_FORMAT_B8G8R8A8_UNORM && candidate.format != VK_FORMAT_R8G8B8A8_UNORM) {
			return false;
		}
		VkFormatProperties properties;
		vkGetPhysicalDeviceFormatProperties(physicalDevice, candidate.format, &properties);
		return candidate.colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR &&
			   (properties.optimalTilingFeatures & VK_FORMAT_FEATURE_BLIT_DST_BIT);
	});
	if (format == formats.end()) {
		throw std::runtime_error("No 8-bit UNORM surface format that can be a blit destination");
	}
	data.format = *format;

	check(
		vkGetPhysicalDeviceSurfacePresentModesKHR(physicalDevice, data.surface, &count, nullptr),
		"vkGetPhysicalDeviceSurfacePresentModesKHR"
	);
	std::vector<VkPresentModeKHR> modes(count);
	check(
		vkGetPhysicalDeviceSurfacePresentModesKHR(physicalDevice, data.surface, &count, modes.data()),
		"vkGetPhysicalDeviceSurfacePresentModesKHR"
	);
	for (VkPresentModeKHR mode : {VK_PRESENT_MODE_MAILBOX_KHR, VK_PRESENT_MODE_IMMEDIATE_KHR}) {
		if (std::ranges::find(modes, mode) != modes.end()) {
			data.mode = mode;
			break;
		}
	}

	VkCommandPoolCreateInfo poolInfo = {
		.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO,
		.queueFamilyIndex = queueFamily,
	};
	check(vkCreateCommandPool(device, &poolInfo, nullptr, &data.pool), "vkCreateCommandPool");
	VkCommandBufferAllocateInfo commandInfo = {
		.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,
		.commandPool = data.pool,
		.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY,
		.commandBufferCount = 1,
	};
	check(vkAllocateCommandBuffers(device, &commandInfo, &data.commands), "vkAllocateCommandBuffers");
	VkFenceCreateInfo fenceInfo = {.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
	check(vkCreateFence(device, &fenceInfo, nullptr, &data.fence), "vkCreateFence");
	VkSemaphoreCreateInfo semaphoreInfo = {.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
	check(vkCreateSemaphore(device, &semaphoreInfo, nullptr, &data.acquired), "vkCreateSemaphore");
	return {swapchains.insert(std::move(data))};
}

Pipeline VulkanDevice::pipeline(const PipelineDesc& pipelineDesc)
{
	if (auto entry = pipelineCache.find(pipelineDesc); entry != pipelineCache.end()) {
		return entry->second;
	}

	const VkPipelineShaderStageCreateInfo stages[2] = {
		{
			.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,
			.stage = VK_SHADER_STAGE_VERTEX_BIT,
			.module = shaders[pipelineDesc.vertex.index - 1],
			.pName = "main",
		},
		{
			.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,
			.stage = VK_SHADER_STAGE_FRAGMENT_BIT,
			.module = shaders[pipelineDesc.fragment.index - 1],
			.pName = "main",
		},
	};

	VkVertexInputBindingDescription bindings[maxStreams];
	for (uint32_t i = 0; i < pipelineDesc.layout.streamCount; i++) {
		bindings[i] = {
			.binding = i,
			.stride = pipelineDesc.layout.streams[i].stride,
			.inputRate =
				pipelineDesc.layout.streams[i].instanced ? VK_VERTEX_INPUT_RATE_INSTANCE : VK_VERTEX_INPUT_RATE_VERTEX,
		};
	}
	VkVertexInputAttributeDescription attributes[maxAttributes];
	for (uint32_t i = 0; i < pipelineDesc.layout.attributeCount; i++) {
		const VertexAttribute& attribute = pipelineDesc.layout.attributes[i];
		attributes[i] = {
			.location = attribute.location,
			.binding = attribute.stream,
			.format = toFormat(attribute.format),
			.offset = attribute.offset,
		};
	}
	VkPipelineVertexInputStateCreateInfo vertexInputInfo = {
		.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO,
		.vertexBindingDescriptionCount = pipelineDesc.layout.streamCount,
		.pVertexBindingDescriptions = bindings,
		.vertexAttributeDescriptionCount = pipelineDesc.layout.attributeCount,
		.pVertexAttributeDescriptions = attributes,
	};

	VkPipelineInputAssemblyStateCreateInfo inputAssemblyInfo = {
		.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO,
		.topology = toTopology(pipelineDesc.topology),
	};

	VkPipelineViewportStateCreateInfo viewportInfo = {
		.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO,
		.viewportCount = 1,
		.scissorCount = 1,
	};

	VkPipelineRasterizationStateCreateInfo rasterizationInfo = {
		.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO,
		.polygonMode = VK_POLYGON_MODE_FILL,
		.cullMode = toCull(pipelineDesc.cull),
		.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE,
		.depthBiasEnable = pipelineDesc.depth.bias != 0.0f || pipelineDesc.depth.slopeBias != 0.0f,
		.depthBiasConstantFactor = pipelineDesc.depth.bias,
		.depthBiasSlopeFactor = pipelineDesc.depth.slopeBias,
		.lineWidth = 1.0f,
	};

	const bool multisampled = pipelineDesc.samples > 1;
	VkPipelineRasterizationLineStateCreateInfoKHR lineStateInfo = {
		.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_LINE_STATE_CREATE_INFO_KHR,
		.lineRasterizationMode =
			multisampled ? VK_LINE_RASTERIZATION_MODE_RECTANGULAR_KHR : VK_LINE_RASTERIZATION_MODE_BRESENHAM_KHR,
	};
	if ((multisampled ? rectangularLines : bresenhamLines) &&
		(pipelineDesc.topology == Topology::LineList || pipelineDesc.topology == Topology::LineStrip)) {
		rasterizationInfo.pNext = &lineStateInfo;
	}

	VkPipelineMultisampleStateCreateInfo multisampleInfo = {
		.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO,
		.rasterizationSamples = static_cast<VkSampleCountFlagBits>(pipelineDesc.samples),
	};

	VkPipelineDepthStencilStateCreateInfo depthStencilInfo = {
		.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO,
		.depthTestEnable = VK_TRUE,
		.depthWriteEnable = pipelineDesc.depth.write,
		.depthCompareOp = toCompare(pipelineDesc.depth.compare),
		.stencilTestEnable = pipelineDesc.stencil.enabled,
		.front = toStencil(pipelineDesc.stencil.front, pipelineDesc.stencil.compare),
		.back = toStencil(pipelineDesc.stencil.back, pipelineDesc.stencil.compare),
	};

	VkPipelineColorBlendAttachmentState attachment = {
		.blendEnable = pipelineDesc.blend.enabled,
		.srcColorBlendFactor = toFactor(pipelineDesc.blend.source),
		.dstColorBlendFactor = toFactor(pipelineDesc.blend.destination),
		.colorBlendOp = VK_BLEND_OP_ADD,
		.srcAlphaBlendFactor = toFactor(pipelineDesc.blend.source),
		.dstAlphaBlendFactor = toFactor(pipelineDesc.blend.destination),
		.alphaBlendOp = VK_BLEND_OP_ADD,
		.colorWriteMask = (pipelineDesc.colorMask.red ? VK_COLOR_COMPONENT_R_BIT : 0u) |
						  (pipelineDesc.colorMask.green ? VK_COLOR_COMPONENT_G_BIT : 0u) |
						  (pipelineDesc.colorMask.blue ? VK_COLOR_COMPONENT_B_BIT : 0u) |
						  (pipelineDesc.colorMask.alpha ? VK_COLOR_COMPONENT_A_BIT : 0u),
	};
	VkPipelineColorBlendStateCreateInfo blendInfo = {
		.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO,
		.attachmentCount = 1,
		.pAttachments = &attachment,
	};

	const VkDynamicState dynamicStates[3] = {
		VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR, VK_DYNAMIC_STATE_STENCIL_REFERENCE
	};
	VkPipelineDynamicStateCreateInfo dynamicInfo = {
		.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO,
		.dynamicStateCount = 3,
		.pDynamicStates = dynamicStates,
	};

	VkGraphicsPipelineCreateInfo pipelineInfo = {
		.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO,
		.stageCount = 2,
		.pStages = stages,
		.pVertexInputState = &vertexInputInfo,
		.pInputAssemblyState = &inputAssemblyInfo,
		.pViewportState = &viewportInfo,
		.pRasterizationState = &rasterizationInfo,
		.pMultisampleState = &multisampleInfo,
		.pDepthStencilState = &depthStencilInfo,
		.pColorBlendState = &blendInfo,
		.pDynamicState = &dynamicInfo,
		.layout = pipelineLayout,
		.renderPass = renderPass(pipelineDesc.samples, true, true, true, false),
	};
	VkPipeline created;
	check(
		vkCreateGraphicsPipelines(device, VK_NULL_HANDLE, 1, &pipelineInfo, nullptr, &created),
		"vkCreateGraphicsPipelines"
	);
	pipelines.push_back(created);
	return pipelineCache[pipelineDesc] = {static_cast<uint32_t>(pipelines.size())};
}

void VulkanDevice::destroy(Buffer buffer)
{
	BufferData data = buffers.take(buffer.index);
	if (data.uniform) {
		std::erase_if(uniformSets, [&](const auto& entry) {
			if (static_cast<uint32_t>(entry.first) != buffer.index &&
				static_cast<uint32_t>(entry.first >> 32) != buffer.index) {
				return false;
			}
			retire({.set = entry.second.set, .pool = entry.second.pool});
			return true;
		});
	}
	retire({.buffer = data.buffer, .allocation = data.allocation});
}

void VulkanDevice::destroy(Texture texture)
{
	std::erase_if(textureSets, [&](const auto& entry) {
		if (std::ranges::find(entry.first.textures, texture.index) == std::end(entry.first.textures)) {
			return false;
		}
		retire({.set = entry.second.set, .pool = entry.second.pool});
		return true;
	});
	ImageData data = textures.take(texture.index);
	retire({.image = data.image, .view = data.view, .allocation = data.allocation});
}

void VulkanDevice::destroy(Target target)
{
	TargetData data = targets.take(target.index);
	destroy(data.depthTexture);
	retire({.framebuffer = data.framebuffer});
	for (const ImageData* image : {&data.color, &data.multisample, &data.depth}) {
		retire({.image = image->image, .view = image->view, .allocation = image->allocation});
	}
}

void VulkanDevice::destroy(Swapchain swapchain)
{
	SwapchainData data = swapchains.take(swapchain.index);
	check(vkQueueWaitIdle(queue), "vkQueueWaitIdle");
	wait(data);
	release(data);
}

VkRenderPass VulkanDevice::renderPass(
	uint32_t samples, bool clearColor, bool clearDepth, bool clearStencil, bool sampleDepth
)
{
	const uint32_t key = samples << 4 | (sampleDepth ? 8u : 0u) | (clearColor ? 4u : 0u) | (clearDepth ? 2u : 0u) |
						 (clearStencil ? 1u : 0u);
	VkRenderPass& pass = renderPasses[key];
	if (pass) {
		return pass;
	}

	const VkImageLayout depthLayout = sampleDepth ? VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL
												  : VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;

	const VkAttachmentDescription attachments[2] = {
		{
			.format = VK_FORMAT_R8G8B8A8_UNORM,
			.samples = static_cast<VkSampleCountFlagBits>(samples),
			.loadOp = clearColor ? VK_ATTACHMENT_LOAD_OP_CLEAR : VK_ATTACHMENT_LOAD_OP_LOAD,
			.storeOp = VK_ATTACHMENT_STORE_OP_STORE,
			.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE,
			.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE,
			.initialLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
			.finalLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
		},
		{
			.format = depthFormat,
			.samples = static_cast<VkSampleCountFlagBits>(samples),
			.loadOp = clearDepth ? VK_ATTACHMENT_LOAD_OP_CLEAR : VK_ATTACHMENT_LOAD_OP_LOAD,
			.storeOp = VK_ATTACHMENT_STORE_OP_STORE,
			.stencilLoadOp = clearStencil ? VK_ATTACHMENT_LOAD_OP_CLEAR : VK_ATTACHMENT_LOAD_OP_LOAD,
			.stencilStoreOp = VK_ATTACHMENT_STORE_OP_STORE,
			.initialLayout = depthLayout,
			.finalLayout = depthLayout,
		},
	};
	const VkAttachmentReference color = {0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
	const VkAttachmentReference depth = {1, depthLayout};
	const VkSubpassDescription subpass = {
		.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS,
		.colorAttachmentCount = 1,
		.pColorAttachments = &color,
		.pDepthStencilAttachment = &depth,
	};
	const VkPipelineStageFlags attachmentStages = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT |
												  VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT |
												  VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
	const VkSubpassDependency dependency = {
		.srcSubpass = VK_SUBPASS_EXTERNAL,
		.dstSubpass = 0,
		.srcStageMask = attachmentStages,
		.dstStageMask = attachmentStages,
		.srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
		.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT |
						 VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
	};
	VkRenderPassCreateInfo renderPassInfo = {
		.sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO,
		.attachmentCount = 2,
		.pAttachments = attachments,
		.subpassCount = 1,
		.pSubpasses = &subpass,
		.dependencyCount = 1,
		.pDependencies = &dependency,
	};
	check(vkCreateRenderPass(device, &renderPassInfo, nullptr, &pass), "vkCreateRenderPass");
	return pass;
}

VkSampler VulkanDevice::sampler(const SamplerDesc& samplerDesc)
{
	VkSampler& handle = samplers[samplerDesc];
	if (handle) {
		return handle;
	}

	const bool anisotropic = samplerDesc.anisotropy > 1.0f && maxSamplerAnisotropy > 1.0f;
	VkSamplerCreateInfo samplerInfo = {
		.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO,
		.magFilter = samplerDesc.magnify == Filter::Nearest ? VK_FILTER_NEAREST : VK_FILTER_LINEAR,
		.minFilter = samplerDesc.minify == Filter::Nearest ? VK_FILTER_NEAREST : VK_FILTER_LINEAR,
		.mipmapMode =
			samplerDesc.mip == MipFilter::Linear ? VK_SAMPLER_MIPMAP_MODE_LINEAR : VK_SAMPLER_MIPMAP_MODE_NEAREST,
		.addressModeU = toAddress(samplerDesc.addressU),
		.addressModeV = toAddress(samplerDesc.addressV),
		.addressModeW = toAddress(samplerDesc.addressV),
		.mipLodBias = samplerDesc.lodBias,
		.anisotropyEnable = anisotropic,
		.maxAnisotropy = anisotropic ? std::min(samplerDesc.anisotropy, maxSamplerAnisotropy) : 1.0f,
		.maxLod = samplerDesc.mip == MipFilter::None ? nonMipmappedMaxLod : VK_LOD_CLAMP_NONE,
		.borderColor = toBorder(samplerDesc.border),
	};
	check(vkCreateSampler(device, &samplerInfo, nullptr, &handle), "vkCreateSampler");
	return handle;
}

VkDescriptorSet VulkanDevice::allocateSet(VkDescriptorSetLayout layout, VkDescriptorPool& pool)
{
	VkDescriptorSetAllocateInfo allocateInfo = {
		.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,
		.descriptorSetCount = 1,
		.pSetLayouts = &layout,
	};
	VkDescriptorSet set = VK_NULL_HANDLE;

	for (VkDescriptorPool candidate : std::views::reverse(descriptorPools)) {
		allocateInfo.descriptorPool = candidate;
		const VkResult result = vkAllocateDescriptorSets(device, &allocateInfo, &set);
		if (result != VK_ERROR_OUT_OF_POOL_MEMORY && result != VK_ERROR_FRAGMENTED_POOL) {
			check(result, "vkAllocateDescriptorSets");
			pool = candidate;
			return set;
		}
	}

	const VkDescriptorPoolSize sizes[2] = {
		{VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, uniformSetsPerPool * uniformBlockCount},
		{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, textureSetsPerPool * maxTextures},
	};
	VkDescriptorPoolCreateInfo poolInfo = {
		.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO,
		.flags = VK_DESCRIPTOR_POOL_CREATE_FREE_DESCRIPTOR_SET_BIT,
		.maxSets = uniformSetsPerPool + textureSetsPerPool,
		.poolSizeCount = 2,
		.pPoolSizes = sizes,
	};
	check(vkCreateDescriptorPool(device, &poolInfo, nullptr, &pool), "vkCreateDescriptorPool");
	descriptorPools.push_back(pool);
	allocateInfo.descriptorPool = pool;
	check(vkAllocateDescriptorSets(device, &allocateInfo, &set), "vkAllocateDescriptorSets");
	return set;
}

VkDescriptorSet VulkanDevice::uniformSet(Buffer shared, Buffer draw)
{
	BoundSet& bound = uniformSets[static_cast<uint64_t>(shared.index) << 32 | draw.index];
	if (bound.set) {
		return bound.set;
	}

	bound.set = allocateSet(uniformLayout, bound.pool);
	const VkDescriptorBufferInfo bufferInfos[uniformBlockCount] = {
		{buffers[shared.index].buffer, 0, sharedBlockSize},
		{buffers[draw.index].buffer, 0, drawBlockSize},
	};
	VkWriteDescriptorSet writes[uniformBlockCount];
	for (uint32_t i = 0; i < uniformBlockCount; i++) {
		writes[i] = {
			.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
			.dstSet = bound.set,
			.dstBinding = i,
			.descriptorCount = 1,
			.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC,
			.pBufferInfo = &bufferInfos[i],
		};
	}
	vkUpdateDescriptorSets(device, uniformBlockCount, writes, 0, nullptr);
	return bound.set;
}

VkDescriptorSet VulkanDevice::textureSet(const TextureBinding* bindings)
{
	TextureKey key;
	for (uint32_t i = 0; i < maxTextures; i++) {
		key.textures[i] = bindings[i].texture ? bindings[i].texture.index : fallbackTexture.index;
		key.samplers[i] = sampler(bindings[i].sampler);
	}
	BoundSet& bound = textureSets[key];
	if (bound.set) {
		return bound.set;
	}

	bound.set = allocateSet(textureLayout, bound.pool);
	VkDescriptorImageInfo imageInfos[maxTextures];
	VkWriteDescriptorSet writes[maxTextures];
	for (uint32_t i = 0; i < maxTextures; i++) {
		const ImageData& texture = textures[key.textures[i]];
		imageInfos[i] = {key.samplers[i], texture.view, texture.layout};
		writes[i] = {
			.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
			.dstSet = bound.set,
			.dstBinding = i,
			.descriptorCount = 1,
			.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
			.pImageInfo = &imageInfos[i],
		};
	}
	vkUpdateDescriptorSets(device, maxTextures, writes, 0, nullptr);
	return bound.set;
}

void VulkanDevice::beginFrame()
{
	current = (current + 1) % slotCount;
	Slot& slot = slots[current];
	wait(slot);
	slot.frame = ++frames;
	for (std::vector<Chunk>& chunks : slot.chunks) {
		for (Chunk& chunk : chunks) {
			chunk.used = 0;
		}
	}

	check(vkResetCommandPool(device, slot.pool, 0), "vkResetCommandPool");
	VkCommandBufferBeginInfo beginInfo = {
		.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
		.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT,
	};
	check(vkBeginCommandBuffer(slot.commands, &beginInfo), "vkBeginCommandBuffer");
}

Transient VulkanDevice::allocate(BufferUsage usage, uint32_t size)
{
	const bool uniform = usage == BufferUsage::Uniform;
	const uint32_t alignment = uniform ? static_cast<uint32_t>(uniformAlignment) : vertexAlignment;
	const uint32_t reserve = uniform ? sharedBlockSize : 0;
	std::vector<Chunk>& chunks = slots[current].chunks[static_cast<size_t>(usage)];

	for (Chunk& chunk : chunks) {
		const uint32_t offset = (chunk.used + alignment - 1) / alignment * alignment;
		if (offset + size + reserve <= chunk.size) {
			chunk.used = offset + size;
			return {chunk.buffer, offset, buffers[chunk.buffer.index].mapped + offset};
		}
	}

	uint32_t capacity = chunks.empty() ? initialChunkSize[static_cast<size_t>(usage)] : chunks.back().size * 2;
	capacity = std::max(capacity, size + reserve);
	Chunk chunk = {{buffers.insert(allocateBuffer(capacity, toUsage(usage), hostWrite))}, capacity, size};
	chunks.push_back(chunk);
	return {chunk.buffer, 0, buffers[chunk.buffer.index].mapped};
}

void VulkanDevice::render(const Pass& pass)
{
	const TargetData& target = targets[pass.target.index];
	VkCommandBuffer commands = slots[current].commands;

	VkClearValue clears[2] = {};
	std::memcpy(clears[0].color.float32, pass.color, sizeof(pass.color));
	clears[1].depthStencil = {pass.depth, pass.stencil};
	uint32_t clearCount = pass.clearColor ? 1 : 0;
	if (pass.clearDepth || pass.clearStencil) {
		clearCount = 2;
	}
	const VkImageAspectFlags depthAspect = VK_IMAGE_ASPECT_DEPTH_BIT | VK_IMAGE_ASPECT_STENCIL_BIT;
	if (pass.sampleDepth) {
		transition(
			commands,
			target.depth.image,
			depthAspect,
			VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
			VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL
		);
	}

	VkRenderPassBeginInfo beginInfo = {
		.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO,
		.renderPass = renderPass(
			target.targetDesc.samples, pass.clearColor, pass.clearDepth, pass.clearStencil, pass.sampleDepth
		),
		.framebuffer = target.framebuffer,
		.renderArea = {{0, 0}, {target.targetDesc.width, target.targetDesc.height}},
		.clearValueCount = clearCount,
		.pClearValues = clears,
	};
	vkCmdBeginRenderPass(commands, &beginInfo, VK_SUBPASS_CONTENTS_INLINE);

	const VkViewport viewport = {
		0.0f,
		static_cast<float>(target.targetDesc.height),
		static_cast<float>(target.targetDesc.width),
		-static_cast<float>(target.targetDesc.height),
		0.0f,
		1.0f,
	};
	vkCmdSetViewport(commands, 0, 1, &viewport);
	vkCmdSetScissor(commands, 0, 1, &beginInfo.renderArea);

	VkPipeline boundPipeline = VK_NULL_HANDLE;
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
		VkPipeline next = pipelines[draw.pipeline.index - 1];
		if (next != boundPipeline) {
			vkCmdBindPipeline(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, next);
			boundPipeline = next;
		}

		if (!previous || draw.sharedBlock.buffer != previous->sharedBlock.buffer ||
			draw.drawBlock.buffer != previous->drawBlock.buffer ||
			draw.sharedBlock.offset != previous->sharedBlock.offset ||
			draw.drawBlock.offset != previous->drawBlock.offset) {
			const Buffer sharedBuffer = draw.sharedBlock.buffer ? draw.sharedBlock.buffer : fallbackUniform;
			const Buffer drawBuffer = draw.drawBlock.buffer ? draw.drawBlock.buffer : fallbackUniform;
			VkDescriptorSet uniforms = uniformSet(sharedBuffer, drawBuffer);
			const uint32_t offsets[uniformBlockCount] = {draw.sharedBlock.offset, draw.drawBlock.offset};
			vkCmdBindDescriptorSets(
				commands, VK_PIPELINE_BIND_POINT_GRAPHICS, pipelineLayout, 0, 1, &uniforms, uniformBlockCount, offsets
			);
		}

		if (!previous || !std::ranges::equal(draw.textures, previous->textures)) {
			VkDescriptorSet sampled = textureSet(draw.textures);
			vkCmdBindDescriptorSets(
				commands, VK_PIPELINE_BIND_POINT_GRAPHICS, pipelineLayout, 1, 1, &sampled, 0, nullptr
			);
		}

		if (draw.stencilReference != boundReference) {
			vkCmdSetStencilReference(commands, VK_STENCIL_FACE_FRONT_AND_BACK, draw.stencilReference);
			boundReference = draw.stencilReference;
		}

		if (draw.scissor != boundScissor) {
			VkRect2D scissor = beginInfo.renderArea;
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
				scissor = {{left, top}, {static_cast<uint32_t>(right - left), static_cast<uint32_t>(bottom - top)}};
			}
			vkCmdSetScissor(commands, 0, 1, &scissor);
			boundScissor = draw.scissor;
		}

		for (uint32_t stream = 0; stream < maxStreams; stream++) {
			const Buffer vertices = draw.vertexBuffers[stream];
			const uint32_t offset = draw.vertexOffsets[stream];
			if (vertices && (!previous || vertices != previous->vertexBuffers[stream] ||
							 offset != previous->vertexOffsets[stream])) {
				const VkDeviceSize start = offset;
				vkCmdBindVertexBuffers(commands, stream, 1, &buffers[vertices.index].buffer, &start);
			}
		}
		if (draw.indexBuffer) {
			if (draw.indexBuffer != boundIndices.buffer || draw.indexOffset != boundIndices.offset ||
				draw.indexFormat != boundIndices.format) {
				vkCmdBindIndexBuffer(
					commands,
					buffers[draw.indexBuffer.index].buffer,
					draw.indexOffset,
					draw.indexFormat == IndexFormat::Uint16 ? VK_INDEX_TYPE_UINT16 : VK_INDEX_TYPE_UINT32
				);
				boundIndices = {draw.indexBuffer, draw.indexOffset, draw.indexFormat};
			}
			vkCmdDrawIndexed(commands, draw.count, draw.instances, 0, 0, 0);
		}
		else {
			vkCmdDraw(commands, draw.count, draw.instances, 0, 0);
		}
		previous = &draw;
	}

	vkCmdEndRenderPass(commands);

	if (pass.sampleDepth) {
		transition(
			commands,
			target.depth.image,
			depthAspect,
			VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL,
			VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL
		);
	}
}

void VulkanDevice::endFrame()
{
	Slot& slot = slots[current];
	for (const std::vector<Chunk>& chunks : slot.chunks) {
		for (const Chunk& chunk : chunks) {
			if (chunk.used) {
				check(
					vmaFlushAllocation(allocator, buffers[chunk.buffer.index].allocation, 0, chunk.used),
					"vmaFlushAllocation"
				);
			}
		}
	}

	check(vkEndCommandBuffer(slot.commands), "vkEndCommandBuffer");
	submit(slot.commands, slot.fence);
	slot.submitted = true;
}

void VulkanDevice::read(Target target, std::span<std::byte> pixels)
{
	const TargetData& data = targets[target.index];
	if (pixels.size() !=
		static_cast<size_t>(data.targetDesc.width) * data.targetDesc.height * texelSize(Format::Rgba8)) {
		throw std::invalid_argument("Target read size does not match the target");
	}
	BufferData buffer = allocateBuffer(pixels.size(), VK_BUFFER_USAGE_TRANSFER_DST_BIT, hostRead);
	retire({.buffer = buffer.buffer, .allocation = buffer.allocation});

	VkCommandBuffer commands = uploadCommands();
	prepareCopy(commands, data);
	VkBufferImageCopy region = {
		.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1},
		.imageExtent = {data.targetDesc.width, data.targetDesc.height, 1},
	};
	vkCmdCopyImageToBuffer(commands, data.color.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, buffer.buffer, 1, &region);
	transition(
		commands,
		data.color.image,
		VK_IMAGE_ASPECT_COLOR_BIT,
		VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
		VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL
	);

	submit(VK_NULL_HANDLE, VK_NULL_HANDLE);
	check(vkQueueWaitIdle(queue), "vkQueueWaitIdle");
	check(vmaInvalidateAllocation(allocator, buffer.allocation, 0, VK_WHOLE_SIZE), "vmaInvalidateAllocation");
	std::memcpy(pixels.data(), buffer.mapped, pixels.size());
}

void VulkanDevice::setOverlays(Swapchain swapchain, std::span<const Overlay> overlays)
{
	swapchains[swapchain.index].overlays.assign(overlays.begin(), overlays.end());
}

void VulkanDevice::present(Swapchain swapchain, Target target)
{
	SwapchainData& data = swapchains[swapchain.index];
	const TargetData& source = targets[target.index];
	wait(data);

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

	VkExtent2D bounds = {};
	for (const Layer& layer : layers) {
		bounds.width = std::max(bounds.width, static_cast<uint32_t>(layer.x) + layer.target->targetDesc.width);
		bounds.height = std::max(bounds.height, static_cast<uint32_t>(layer.y) + layer.target->targetDesc.height);
	}

	uint32_t index = 0;
	VkResult acquired = VK_ERROR_OUT_OF_DATE_KHR;
	for (int attempt = 0; attempt < 2 && acquired == VK_ERROR_OUT_OF_DATE_KHR; attempt++) {
		const bool sized = data.extent.width == bounds.width && data.extent.height == bounds.height;
		if ((data.stale || !sized) && !prepare(data, bounds)) {
			return;
		}
		acquired = vkAcquireNextImageKHR(device, data.swapchain, UINT64_MAX, data.acquired, VK_NULL_HANDLE, &index);
		data.stale = acquired == VK_ERROR_OUT_OF_DATE_KHR;
	}
	if (acquired == VK_ERROR_OUT_OF_DATE_KHR) {
		return;
	}
	if (acquired == VK_SUBOPTIMAL_KHR) {
		data.stale = true;
	}
	else {
		check(acquired, "vkAcquireNextImageKHR");
	}

	check(vkResetCommandPool(device, data.pool, 0), "vkResetCommandPool");
	VkCommandBufferBeginInfo beginInfo = {
		.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
		.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT,
	};
	check(vkBeginCommandBuffer(data.commands, &beginInfo), "vkBeginCommandBuffer");

	const VkImage image = data.images[index];
	const VkPipelineStageFlags copyStage = VK_PIPELINE_STAGE_TRANSFER_BIT;
	for (const Layer& layer : layers) {
		prepareCopy(data.commands, *layer.target);
	}
	transition(
		data.commands,
		image,
		VK_IMAGE_ASPECT_COLOR_BIT,
		VK_IMAGE_LAYOUT_UNDEFINED,
		{copyStage, 0},
		VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL
	);
	if (layers.size() == 1) {
		const VkImageBlit region = {
			.srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1},
			.srcOffsets =
				{{},
				 {static_cast<int32_t>(source.targetDesc.width), static_cast<int32_t>(source.targetDesc.height), 1}},
			.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1},
			.dstOffsets = {{}, {static_cast<int32_t>(data.extent.width), static_cast<int32_t>(data.extent.height), 1}},
		};
		vkCmdBlitImage(
			data.commands,
			source.color.image,
			VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
			image,
			VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
			1,
			&region,
			VK_FILTER_NEAREST
		);
	}
	else {
		const VkClearColorValue black = {};
		const VkImageSubresourceRange range = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
		vkCmdClearColorImage(data.commands, image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &black, 1, &range);
		VkImageMemoryBarrier barrier = {
			.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
			.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
			.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
			.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
			.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
			.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
			.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
			.image = image,
			.subresourceRange = range,
		};
		vkCmdPipelineBarrier(data.commands, copyStage, copyStage, 0, 0, nullptr, 0, nullptr, 1, &barrier);
		for (const Layer& layer : layers) {
			const int32_t width = std::min(
				static_cast<int32_t>(layer.target->targetDesc.width), static_cast<int32_t>(data.extent.width) - layer.x
			);
			const int32_t height = std::min(
				static_cast<int32_t>(layer.target->targetDesc.height),
				static_cast<int32_t>(data.extent.height) - layer.y
			);
			if (width <= 0 || height <= 0) {
				continue;
			}
			const VkImageBlit region = {
				.srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1},
				.srcOffsets = {{}, {width, height, 1}},
				.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1},
				.dstOffsets = {{layer.x, layer.y, 0}, {layer.x + width, layer.y + height, 1}},
			};
			vkCmdBlitImage(
				data.commands,
				layer.target->color.image,
				VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
				image,
				VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
				1,
				&region,
				VK_FILTER_NEAREST
			);
		}
	}
	transition(
		data.commands,
		image,
		VK_IMAGE_ASPECT_COLOR_BIT,
		VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
		VK_IMAGE_LAYOUT_PRESENT_SRC_KHR
	);
	for (const Layer& layer : layers) {
		transition(
			data.commands,
			layer.target->color.image,
			VK_IMAGE_ASPECT_COLOR_BIT,
			VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
			VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL
		);
	}
	check(vkEndCommandBuffer(data.commands), "vkEndCommandBuffer");

	VkSubmitInfo submitInfo = {
		.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO,
		.waitSemaphoreCount = 1,
		.pWaitSemaphores = &data.acquired,
		.pWaitDstStageMask = &copyStage,
		.commandBufferCount = 1,
		.pCommandBuffers = &data.commands,
		.signalSemaphoreCount = 1,
		.pSignalSemaphores = &data.copied[index],
	};
	check(vkQueueSubmit(queue, 1, &submitInfo, data.fence), "vkQueueSubmit");
	data.submitted = true;
	data.frame = frames;

	VkPresentInfoKHR presentInfo = {
		.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR,
		.waitSemaphoreCount = 1,
		.pWaitSemaphores = &data.copied[index],
		.swapchainCount = 1,
		.pSwapchains = &data.swapchain,
		.pImageIndices = &index,
	};
	const VkResult presented = vkQueuePresentKHR(queue, &presentInfo);
	if (presented == VK_ERROR_OUT_OF_DATE_KHR || presented == VK_SUBOPTIMAL_KHR) {
		data.stale = true;
	}
	else {
		check(presented, "vkQueuePresentKHR");
	}
}

} // namespace RBX::Gpu
