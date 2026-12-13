#ifndef GPU_VULKAN_VULKANDEVICE_H
#define GPU_VULKAN_VULKANDEVICE_H

#include "gpu/Device.h"

#include <map>
#include <unordered_map>
#include <vector>
#include <vk_mem_alloc.h>
#include <volk.h>

namespace RBX::Gpu {

template <typename T>
class Table
{
public:
	uint32_t insert(T item)
	{
		if (free.empty()) {
			items.push_back(std::move(item));
			return static_cast<uint32_t>(items.size());
		}
		uint32_t index = free.back();
		free.pop_back();
		items[index - 1] = std::move(item);
		return index;
	}

	T take(uint32_t index)
	{
		T item = std::move(items[index - 1]);
		items[index - 1] = T();
		free.push_back(index);
		return item;
	}

	T& operator[](uint32_t index) { return items[index - 1]; }

	auto begin() { return items.begin(); }
	auto end() { return items.end(); }

private:
	std::vector<T> items;
	std::vector<uint32_t> free;
};

struct BufferData
{
	VkBuffer buffer = VK_NULL_HANDLE;
	VmaAllocation allocation = nullptr;
	std::byte* mapped = nullptr;
	bool uniform = false;
};

struct ImageData
{
	VkImage image = VK_NULL_HANDLE;
	VmaAllocation allocation = nullptr;
	VkImageView view = VK_NULL_HANDLE;
	VkImageLayout layout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
	VkFormat format = VK_FORMAT_UNDEFINED;
	VkComponentMapping mapping = {};
	uint32_t levels = 1;
};

struct TargetData
{
	TargetDesc targetDesc;
	ImageData color;
	ImageData multisample;
	ImageData depth;
	Texture depthTexture;
	VkFramebuffer framebuffer = VK_NULL_HANDLE;
};

struct SwapchainData
{
	VkSurfaceKHR surface = VK_NULL_HANDLE;
	VkSurfaceFormatKHR format = {};
	VkPresentModeKHR mode = VK_PRESENT_MODE_FIFO_KHR;
	VkSwapchainKHR swapchain = VK_NULL_HANDLE;
	VkExtent2D extent = {};
	std::vector<Overlay> overlays;
	std::vector<VkImage> images;
	std::vector<VkSemaphore> copied;
	VkCommandPool pool = VK_NULL_HANDLE;
	VkCommandBuffer commands = VK_NULL_HANDLE;
	VkFence fence = VK_NULL_HANDLE;
	VkSemaphore acquired = VK_NULL_HANDLE;
	uint64_t frame = 0;
	bool submitted = false;
	bool stale = true;
};

struct Retired
{
	VkBuffer buffer = VK_NULL_HANDLE;
	VkImage image = VK_NULL_HANDLE;
	VkImageView view = VK_NULL_HANDLE;
	VmaAllocation allocation = nullptr;
	VkFramebuffer framebuffer = VK_NULL_HANDLE;
	VkCommandBuffer commands = VK_NULL_HANDLE;
	VkDescriptorSet set = VK_NULL_HANDLE;
	VkDescriptorPool pool = VK_NULL_HANDLE;
};

constexpr size_t bufferUsageCount = static_cast<size_t>(BufferUsage::Uniform) + 1;

struct Chunk
{
	Buffer buffer;
	uint32_t size = 0;
	uint32_t used = 0;
};

struct Slot
{
	VkCommandPool pool = VK_NULL_HANDLE;
	VkCommandBuffer commands = VK_NULL_HANDLE;
	VkFence fence = VK_NULL_HANDLE;
	uint64_t frame = 0;
	bool submitted = false;
	std::vector<Chunk> chunks[bufferUsageCount];
	std::vector<Retired> retired;
};

struct BoundSet
{
	VkDescriptorSet set = VK_NULL_HANDLE;
	VkDescriptorPool pool = VK_NULL_HANDLE;
};

struct TextureKey
{
	uint32_t textures[maxTextures];
	VkSampler samplers[maxTextures];

	bool operator==(const TextureKey&) const = default;
};

struct TextureKeyHash
{
	size_t operator()(const TextureKey& key) const;
};

struct SamplerHash
{
	size_t operator()(const SamplerDesc& samplerDesc) const;
};

class VulkanDevice : public Device
{
public:
	explicit VulkanDevice(const DeviceDesc& deviceDesc);
	~VulkanDevice() override;

	const Adapter& adapter() const override { return description; }
	uint32_t sampleCounts() const override { return supportedSampleCounts; }
	uint32_t depthBits() const override { return depthFormat == VK_FORMAT_D24_UNORM_S8_UINT ? 24 : 32; }
	uint32_t maxTextureSize() const override { return maxImageDimension2D; }
	void* presentationInstance() const override { return instance; }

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
	static constexpr uint32_t slotCount = 2;

	void cleanup();
	void selectPhysicalDevice();
	void describeAdapter();
	void createLogicalDevice();
	void createLayouts();

	BufferData allocateBuffer(VkDeviceSize size, VkBufferUsageFlags usage, VmaAllocationCreateFlags flags);
	ImageData allocateImage(
		const VkImageCreateInfo& imageInfo, VkImageViewType type, VkImageAspectFlags aspect, VkComponentMapping mapping
	);
	BufferData stage(std::span<const std::byte> data);
	VkCommandBuffer uploadCommands();
	void submit(VkCommandBuffer frameCommands, VkFence fence);
	void wait(Slot& slot);
	void wait(SwapchainData& swapchain);
	bool prepare(SwapchainData& swapchain, VkExtent2D fallback);
	void release(SwapchainData& swapchain);
	void release(const Retired& retired);
	void retire(const Retired& retired);

	VkRenderPass renderPass(uint32_t samples, bool clearColor, bool clearDepth, bool clearStencil, bool sampleDepth);
	VkSampler sampler(const SamplerDesc& samplerDesc);
	VkDescriptorSet allocateSet(VkDescriptorSetLayout layout, VkDescriptorPool& pool);
	VkDescriptorSet uniformSet(Buffer shared, Buffer draw);
	VkDescriptorSet textureSet(const TextureBinding* bindings);

	VkInstance instance = VK_NULL_HANDLE;
	bool presentation = false;
	VkPhysicalDevice physicalDevice = VK_NULL_HANDLE;
	Adapter description;
	VkDevice device = VK_NULL_HANDLE;
	VkQueue queue = VK_NULL_HANDLE;
	uint32_t queueFamily = 0;
	VmaAllocator allocator = nullptr;
	VkFormat depthFormat = VK_FORMAT_UNDEFINED;
	VkDeviceSize uniformAlignment = 0;
	float maxSamplerAnisotropy = 0.0f;
	uint32_t maxImageDimension2D = 0;
	uint32_t supportedSampleCounts = 0;
	bool rectangularLines = false;
	bool bresenhamLines = false;

	VkDescriptorSetLayout uniformLayout = VK_NULL_HANDLE;
	VkDescriptorSetLayout textureLayout = VK_NULL_HANDLE;
	VkPipelineLayout pipelineLayout = VK_NULL_HANDLE;
	std::vector<VkDescriptorPool> descriptorPools;
	std::unordered_map<uint64_t, BoundSet> uniformSets;
	std::unordered_map<TextureKey, BoundSet, TextureKeyHash> textureSets;
	std::unordered_map<SamplerDesc, VkSampler, SamplerHash> samplers;
	std::unordered_map<uint32_t, VkRenderPass> renderPasses;

	VkCommandPool uploadPool = VK_NULL_HANDLE;
	VkCommandBuffer upload = VK_NULL_HANDLE;
	std::vector<Retired> staged;

	Table<BufferData> buffers;
	Table<ImageData> textures;
	Table<TargetData> targets;
	Table<SwapchainData> swapchains;
	std::vector<VkShaderModule> shaders;
	std::map<std::vector<uint32_t>, Shader> shaderCache;
	std::vector<VkPipeline> pipelines;
	std::map<PipelineDesc, Pipeline> pipelineCache;

	Buffer fallbackUniform;
	Texture fallbackTexture;

	Slot slots[slotCount];
	uint32_t current = 0;
	uint64_t frames = 0;
};

} // namespace RBX::Gpu

#endif // GPU_VULKAN_VULKANDEVICE_H
