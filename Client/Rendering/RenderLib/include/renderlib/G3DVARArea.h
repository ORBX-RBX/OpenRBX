#ifndef RENDERLIB_G3DVARAREA_H
#define RENDERLIB_G3DVARAREA_H

#include "gpu/Device.h"

#include <G3D/ReferenceCount.h>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace RBX::Render {

typedef G3D::ReferenceCountedPointer<class G3DVARArea> G3DVARAreaRef;

class G3DVARArea : public G3D::ReferenceCountedObject
{
public:
	enum UsageHint
	{
		WRITE_ONCE,
		WRITE_EVERY_FEW_FRAMES,
		WRITE_EVERY_FRAME
	};

private:
	friend class G3DVAR;
	friend class G3DRenderDevice;

	size_t allocated;
	uint64_t generation;
	size_t size;
	UsageHint hint;
	std::vector<std::byte> basePointer;
	Gpu::Device* bufferDevice;
	Gpu::Buffer buffer;
	uint32_t bufferOffset;
	uint64_t bufferGeneration;
	size_t bufferAllocated;
	uint64_t bufferFrame;

	G3DVARArea(size_t _size, UsageHint hint);

	void updateAllocation(size_t newAllocation) { allocated += newAllocation; }

	void release();
	Gpu::Buffer bind(Gpu::Device& device, uint64_t frame, uint32_t& offset);

	static void freeRetired(Gpu::Device& device);

public:
	static G3DVARAreaRef create(size_t s, UsageHint h = WRITE_EVERY_FRAME);

	~G3DVARArea() override;

	size_t totalSize() const { return size; }

	size_t freeSize() const { return size - allocated; }

	size_t allocatedSize() const { return allocated; }

	uint64_t currentGeneration() const { return generation; }

	void reset();

	static void cleanupAllVARAreas(Gpu::Device& device);

	static size_t sizeOfAllVARAreasInMemory();
};

} // namespace RBX::Render

#endif // RENDERLIB_G3DVARAREA_H
