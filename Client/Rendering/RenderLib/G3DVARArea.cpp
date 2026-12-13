#include "renderlib/G3DVARArea.h"

#include <algorithm>
#include <mutex>
#include <span>
#include <utility>

namespace RBX::Render {

namespace {

struct Registry
{
	std::mutex mutex;
	std::vector<G3DVARArea*> allVARAreas;
	std::vector<std::pair<Gpu::Device*, Gpu::Buffer>> retired;
	size_t sizeOfAllVARAreasInMemory = 0;
};

Registry& registry()
{
	static Registry* instance = new Registry();
	return *instance;
}

} // namespace

G3DVARAreaRef G3DVARArea::create(size_t s, UsageHint h)
{
	return new G3DVARArea(s, h);
}

G3DVARArea::G3DVARArea(size_t _size, UsageHint hint)
	: allocated(0), generation(1), size(_size), hint(hint), basePointer(_size), bufferDevice(nullptr), bufferOffset(0),
	  bufferGeneration(0), bufferAllocated(0), bufferFrame(0)
{
	Registry& r = registry();
	std::scoped_lock lock(r.mutex);
	r.allVARAreas.push_back(this);
	r.sizeOfAllVARAreasInMemory += size;
}

G3DVARArea::~G3DVARArea()
{
	release();

	Registry& r = registry();
	std::scoped_lock lock(r.mutex);
	std::erase(r.allVARAreas, this);
	r.sizeOfAllVARAreasInMemory -= size;
}

void G3DVARArea::reset()
{
	++generation;
	allocated = 0;
}

void G3DVARArea::release()
{
	if (buffer && hint != WRITE_EVERY_FRAME) {
		Registry& r = registry();
		std::scoped_lock lock(r.mutex);
		r.retired.emplace_back(bufferDevice, buffer);
	}

	bufferDevice = nullptr;
	buffer = {};
	bufferGeneration = 0;
}

Gpu::Buffer G3DVARArea::bind(Gpu::Device& device, uint64_t frame, uint32_t& offset)
{
	if (allocated == 0) {
		offset = 0;
		return {};
	}

	bool stale = bufferDevice != &device || bufferGeneration != generation || bufferAllocated != allocated;

	if (hint == WRITE_EVERY_FRAME) {
		if (stale || bufferFrame != frame) {
			Gpu::Transient transient = device.allocate(Gpu::BufferUsage::Vertex, (uint32_t) allocated);
			std::copy_n(basePointer.data(), allocated, transient.data);

			bufferDevice = &device;
			buffer = transient.buffer;
			bufferOffset = transient.offset;
			bufferGeneration = generation;
			bufferAllocated = allocated;
			bufferFrame = frame;
		}
	}
	else if (stale) {
		release();

		bufferDevice = &device;
		buffer = device.createBuffer(Gpu::BufferUsage::Vertex, std::span(basePointer.data(), allocated));
		bufferOffset = 0;
		bufferGeneration = generation;
		bufferAllocated = allocated;
	}

	offset = bufferOffset;
	return buffer;
}

void G3DVARArea::freeRetired(Gpu::Device& device)
{
	Registry& r = registry();
	std::scoped_lock lock(r.mutex);

	std::erase_if(r.retired, [&](const std::pair<Gpu::Device*, Gpu::Buffer>& entry) {
		if (entry.first != &device) {
			return false;
		}

		device.destroy(entry.second);
		return true;
	});
}

void G3DVARArea::cleanupAllVARAreas(Gpu::Device& device)
{
	{
		Registry& r = registry();
		std::scoped_lock lock(r.mutex);

		for (G3DVARArea* area : r.allVARAreas) {
			if (area->bufferDevice == &device) {
				if (area->buffer && area->hint != WRITE_EVERY_FRAME) {
					device.destroy(area->buffer);
				}

				area->bufferDevice = nullptr;
				area->buffer = {};
				area->bufferGeneration = 0;
			}
		}
	}

	freeRetired(device);
}

size_t G3DVARArea::sizeOfAllVARAreasInMemory()
{
	Registry& r = registry();
	std::scoped_lock lock(r.mutex);
	return r.sizeOfAllVARAreasInMemory;
}

} // namespace RBX::Render
