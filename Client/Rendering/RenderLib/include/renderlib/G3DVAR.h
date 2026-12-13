#ifndef RENDERLIB_G3DVAR_H
#define RENDERLIB_G3DVAR_H

#include "gpu/Device.h"
#include "renderlib/G3DVARArea.h"

#include <G3D/Array.h>
#include <G3D/Vector2.h>
#include <G3D/Vector3.h>
#include <G3D/Vector4.h>
#include <cstddef>
#include <cstdint>
#include <type_traits>

namespace RBX::Render {

class G3DVAR
{
private:
	friend class G3DRenderDevice;

	G3DVARAreaRef area;
	size_t _pointer;
	size_t elementSize;
	uint64_t generation;
	Gpu::AttributeFormat underlyingRepresentation;

	void init(
		const void* sourcePtr, int _numElements, G3DVARAreaRef _area, Gpu::AttributeFormat format, size_t eltSize
	);

	template <class T>
	static constexpr Gpu::AttributeFormat formatOf()
	{
		if constexpr (std::is_same_v<T, G3D::Vector2>) {
			return Gpu::AttributeFormat::Float2;
		}
		else if constexpr (std::is_same_v<T, G3D::Vector3>) {
			return Gpu::AttributeFormat::Float3;
		}
		else {
			static_assert(std::is_same_v<T, G3D::Vector4>);
			return Gpu::AttributeFormat::Float4;
		}
	}

public:
	G3DVAR();

	template <class T>
	G3DVAR(const G3D::Array<T>& source, G3DVARAreaRef _area)
	{
		init(source.getCArray(), source.size(), _area, formatOf<T>(), sizeof(T));
	}

	bool valid() const;
};

} // namespace RBX::Render

#endif // RENDERLIB_G3DVAR_H
