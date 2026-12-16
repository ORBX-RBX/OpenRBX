#ifndef RENDERLIB_G3DFONT_H
#define RENDERLIB_G3DFONT_H

#include "gpu/Device.h"
#include "renderlib/G3DRenderDevice.h"
#include "renderlib/G3DTexture.h"

#include <G3D/BinaryInput.h>
#include <G3D/Color4.h>
#include <G3D/Vector2.h>
#include <memory>
#include <string>

namespace RBX::Render {

class G3DFont
{
public:
	enum XAlign
	{
		XALIGN_RIGHT,
		XALIGN_LEFT,
		XALIGN_CENTER
	};

	enum YAlign
	{
		YALIGN_TOP,
		YALIGN_BASELINE,
		YALIGN_CENTER,
		YALIGN_BOTTOM
	};

	enum Spacing
	{
		PROPORTIONAL_SPACING,
		FIXED_SPACING
	};

	static std::shared_ptr<G3DFont> fromFile(Gpu::Device& device, const std::string& filename);

	G3D::Vector2 draw2D(
		G3DRenderDevice* renderDevice,
		const std::string& s,
		const G3D::Vector2& pos2D,
		double size,
		const G3D::Color4& color,
		const G3D::Color4& border,
		XAlign xalign,
		YAlign yalign,
		Spacing spacing
	) const;

	G3D::Vector2 get2DStringBounds(const std::string& s, double size, Spacing spacing) const;

private:
	G3DFont(Gpu::Device& device, G3D::BinaryInput& b);

	G3D::Vector2 computePackedArray(
		const std::string& s, double x, double y, double w, double h, Spacing spacing, G3D::Vector2* array
	) const;

	int subWidth[128];
	int charWidth;
	int charHeight;
	int baseline;
	std::shared_ptr<G3DTexture> texture;
	Gpu::Device* gpuDevice;
};

} // namespace RBX::Render

#endif // RENDERLIB_G3DFONT_H
