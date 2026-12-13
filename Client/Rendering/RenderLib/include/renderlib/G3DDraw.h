#ifndef RENDERLIB_G3DDRAW_H
#define RENDERLIB_G3DDRAW_H

#include "renderlib/G3DRenderDevice.h"

#include <G3D/Color4.h>
#include <G3D/LineSegment.h>
#include <G3D/Ray.h>
#include <G3D/Rect2D.h>

namespace RBX::Render {

class G3DDraw
{
private:
	static const int SPHERE_SECTIONS;

public:
	static void lineSegment(
		const G3D::LineSegment& lineSegment, G3DRenderDevice* renderDevice, const G3D::Color4& color, float scale
	);

	static void ray(const G3D::Ray& ray, G3DRenderDevice* renderDevice, const G3D::Color4& color, float scale);

	static void axes(
		G3DRenderDevice* renderDevice,
		const G3D::Color4& xColor,
		const G3D::Color4& yColor,
		const G3D::Color4& zColor,
		float scale
	);

	static void rect2D(const G3D::Rect2D& rect, G3DRenderDevice* renderDevice, const G3D::Color4& color);
};

} // namespace RBX::Render

#endif // RENDERLIB_G3DDRAW_H
