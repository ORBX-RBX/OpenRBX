#ifndef GPU_COMMON_H
#define GPU_COMMON_H

#include "gpu/Device.h"

#include <functional>
#include <vector>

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

constexpr size_t bufferUsageCount = static_cast<size_t>(BufferUsage::Uniform) + 1;
constexpr uint32_t initialChunkSize[bufferUsageCount] = {1u << 20, 1u << 18, 1u << 18};
constexpr uint32_t vertexAlignment = 4;
constexpr uint32_t stencilMask = 0xff;
constexpr float nonMipmappedMaxLod = 0.25f;
constexpr uint32_t uniformBlockCount = 2;

struct Chunk
{
	Buffer buffer;
	uint32_t size = 0;
	uint32_t used = 0;
};

inline size_t combine(size_t hash, size_t value)
{
	return hash * 31 + value;
}

struct SamplerHash
{
	size_t operator()(const SamplerDesc& samplerDesc) const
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
};

} // namespace RBX::Gpu

#endif // GPU_COMMON_H
