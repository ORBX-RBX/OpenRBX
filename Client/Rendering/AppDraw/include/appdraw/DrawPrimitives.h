#ifndef APPDRAW_DRAWPRIMITIVES_H
#define APPDRAW_DRAWPRIMITIVES_H

#include <G3D/AABox.h>
#include <G3D/Color4.h>
#include <G3D/Vector2.h>

namespace RBX {

namespace Render {
class G3DRenderDevice;
}

class Rect;

class DrawPrimitives
{
public:
	static void rawBox(const G3D::AABox& box, Render::G3DRenderDevice* rd);

	static void rawSphere(float radius, Render::G3DRenderDevice* rd);

	static void rawCylinderAlongX(float radius, float axis, Render::G3DRenderDevice* rd);

	static void rect2d(const Rect& rect, Render::G3DRenderDevice* rd, const G3D::Color4& color);

	static void line2d(
		const G3D::Vector2& p0, const G3D::Vector2& p1, Render::G3DRenderDevice* rd, const G3D::Color4& color
	);

	static void outlineRect2d(const Rect& rect, float thick, Render::G3DRenderDevice* rd, const G3D::Color4& color);
};

} // namespace RBX

#endif // APPDRAW_DRAWPRIMITIVES_H
