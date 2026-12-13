#include "renderlib/G3DVAR.h"

#include <G3D/debugAssert.h>
#include <cstring>

namespace RBX::Render {

G3DVAR::G3DVAR()
	: area(nullptr), _pointer(0), elementSize(0), generation(0), underlyingRepresentation(Gpu::AttributeFormat::Float3)
{
}

bool G3DVAR::valid() const
{
	return !area.isNull() && area->currentGeneration() == generation;
}

void G3DVAR::init(
	const void* sourcePtr, int _numElements, G3DVARAreaRef _area, Gpu::AttributeFormat format, size_t eltSize
)
{
	alwaysAssertM(!_area.isNull(), "Bad VARArea");
	area = _area;
	underlyingRepresentation = format;
	elementSize = eltSize;
	size_t size = elementSize * _numElements;

	generation = area->currentGeneration();
	_pointer = area->allocatedSize();

	size_t pointerOffset = (8 - _pointer % 8) % 8;
	if (_numElements == 0) {
		pointerOffset = 0;
	}

	_pointer += pointerOffset;
	size_t newAlignedSize = size + pointerOffset;

	alwaysAssertM(
		newAlignedSize <= area->freeSize(),
		"VARArea too small to hold new VAR (possibly due to rounding to 8-byte boundaries)."
	);

	if (size > 0) {
		area->updateAllocation(newAlignedSize);
		std::memcpy(area->basePointer.data() + _pointer, sourcePtr, size);
	}
}

} // namespace RBX::Render
