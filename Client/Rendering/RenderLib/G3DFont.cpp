#include "renderlib/G3DFont.h"

#include <G3D/debugAssert.h>
#include <G3D/fileutils.h>
#include <G3D/format.h>
#include <G3D/g3dmath.h>
#include <cstdint>
#include <vector>

namespace RBX::Render {

std::shared_ptr<G3DFont> G3DFont::fromFile(Gpu::Device& device, const std::string& filename)
{
	if (!G3D::fileExists(filename)) {
		debugAssertM(false, G3D::format("Could not load font: %s", filename.c_str()));
		return nullptr;
	}

	G3D::BinaryInput b(filename, G3D::G3D_LITTLE_ENDIAN, true);
	return std::shared_ptr<G3DFont>(new G3DFont(device, b));
}

G3DFont::G3DFont(Gpu::Device& device, G3D::BinaryInput& b)
{
	int ver = b.readInt32();
	debugAssertM(ver == 1, "Can't read font files other than version 1");
	(void) ver;

	for (int c = 0; c < 128; ++c) {
		subWidth[c] = b.readUInt16();
	}

	baseline = b.readUInt16();
	int texWidth = b.readUInt16();
	charWidth = texWidth / 16;
	charHeight = texWidth / 16;

	int width = G3D::ceilPow2(charWidth * 16);
	int height = G3D::ceilPow2(charHeight * 8);

	const uint8_t* ptr = ((uint8_t*) b.getCArray()) + b.getPosition();

	texture = G3DTexture::fromMemory(
		device,
		&ptr,
		Gpu::Format::Alpha8,
		width,
		height,
		Gpu::Format::Alpha8,
		G3DTexture::DIM_2D,
		{.interpolateMode = G3DTexture::TRILINEAR_MIPMAP, .wrapMode = Gpu::Address::Clamp, .maxAnisotropy = 1.0f}
	);
}

G3D::Vector2 G3DFont::computePackedArray(
	const std::string& s, double x, double y, double w, double h, Spacing spacing, G3D::Vector2* array
) const
{
	const double propW = w / charWidth;
	const int n = (int) s.length();

	float sy = h / charHeight;

	float x0 = 0;

	const float mwidth = subWidth[(int) 'M'] * 0.85f * propW;

	int count = -1;
	for (int i = 0; i < n; ++i) {
		char c = s[i] & 127;

		if (c != ' ') {
			int row = c >> 4;
			int col = c & 15;

			float sx = (spacing == PROPORTIONAL_SPACING) ? (charWidth - subWidth[(int) c]) * propW * 0.5f : 0.0f;

			float xx = x - sx;

			++count;
			array[count].x = col * charWidth;
			array[count].y = row * charHeight + 1;

			++count;
			array[count].x = xx;
			array[count].y = y + sy;

			++count;
			array[count].x = col * charWidth;
			array[count].y = (row + 1) * charHeight - 2;

			++count;
			array[count].x = xx;
			array[count].y = y + h - sy;

			xx += w;
			++count;
			array[count].x = (col + 1) * charWidth - 1;
			array[count].y = (row + 1) * charHeight - 2;

			++count;
			array[count].x = xx;
			array[count].y = y + h - sy;

			++count;
			array[count].x = (col + 1) * charWidth - 1;
			array[count].y = row * charHeight + 1;

			++count;
			array[count].x = xx;
			array[count].y = y + sy;
		}

		x += (spacing == PROPORTIONAL_SPACING) ? propW * subWidth[(int) c] : mwidth;
	}

	return G3D::Vector2(x - x0, h);
}

G3D::Vector2 G3DFont::draw2D(
	G3DRenderDevice* renderDevice,
	const std::string& s,
	const G3D::Vector2& pos2D,
	double size,
	const G3D::Color4& color,
	const G3D::Color4& border,
	XAlign xalign,
	YAlign yalign,
	Spacing spacing
) const
{
	debugAssert(renderDevice != nullptr);

	float x = pos2D.x;
	float y = pos2D.y;

	float h = size * 1.5f;
	float w = h * charWidth / charHeight;

	switch (xalign) {
	case XALIGN_RIGHT:
		x -= get2DStringBounds(s, size, spacing).x;
		break;

	case XALIGN_CENTER:
		x -= get2DStringBounds(s, size, spacing).x / 2;
		break;

	default:
		break;
	}

	switch (yalign) {
	case YALIGN_CENTER:
		y -= h / 2.0;
		break;

	case YALIGN_BASELINE:
		y -= baseline * h / (double) charHeight;
		break;

	case YALIGN_BOTTOM:
		y -= h;
		break;

	default:
		break;
	}

	float m[] = {1.0f / texture->texelWidth(), 0, 0, 0, 0, 1.0f / texture->texelHeight(), 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};

	renderDevice->pushState();
	renderDevice->disableLighting();
	renderDevice->setTextureMatrix(0, m);
	renderDevice->setTexture(0, texture);

	renderDevice->setTextureCombineMode(0, G3DRenderDevice::TEX_MODULATE);

	renderDevice->setBlendFunc(G3DRenderDevice::BLEND_SRC_ALPHA, G3DRenderDevice::BLEND_ONE_MINUS_SRC_ALPHA);

	renderDevice->setAlphaTest(G3DRenderDevice::ALPHA_GEQUAL, 1 / 255.0);

	const float b = renderDevice->getBrightScale();

	int numChars = 0;
	for (unsigned int i = 0; i < s.length(); ++i) {
		numChars += ((s[i] % 128) != ' ') ? 1 : 0;
	}
	if (numChars == 0) {
		renderDevice->popState();
		return G3D::Vector2(0, h);
	}

	std::vector<G3D::Vector2> array(numChars * 4 * 2);

	const G3D::Vector2 bounds = computePackedArray(s, x, y, w, h, spacing, array.data());

	int N = numChars * 4;
	std::vector<G3DRenderDevice::Vertex> vertices(N);

	auto drawArrays = [&](float dx, float dy) {
		for (int i = 0; i < N; ++i) {
			const G3D::Vector2& texCoord = array[i * 2];
			const G3D::Vector2& position = array[i * 2 + 1];

			vertices[i] = renderDevice->vertex(G3D::Vector4(position.x + dx, position.y + dy, 0, 1));
			vertices[i].texCoord = renderDevice->transformTexCoord(G3D::Vector4(texCoord, 0, 1));
		}

		renderDevice->sendPrimitive(G3DRenderDevice::QUADS, vertices);
	};

	if (border.a > 0.05f) {
		renderDevice->setColor(G3D::Color4(border.r * b, border.g * b, border.b * b, border.a));
		for (int dy = -1; dy <= 1; dy += 2) {
			for (int dx = -1; dx <= 1; dx += 2) {
				if ((dx != 0) || (dy != 0)) {
					drawArrays(dx, dy);
				}
			}
		}
	}

	renderDevice->setColor(G3D::Color4(color.r * b, color.g * b, color.b * b, color.a));
	drawArrays(0, 0);

	renderDevice->popState();

	return bounds;
}

G3D::Vector2 G3DFont::get2DStringBounds(const std::string& s, double size, Spacing spacing) const
{
	int n = (int) s.length();

	double h = size * 1.5;
	double w = h * charWidth / charHeight;
	double propW = w / charWidth;
	double x = 0;
	double y = h;

	if (spacing == PROPORTIONAL_SPACING) {
		for (int i = 0; i < n; ++i) {
			char c = s[i] & 127;
			x += propW * subWidth[(int) c];
		}
	}
	else {
		x = subWidth[(int) 'M'] * n * 0.85 * propW;
	}

	return G3D::Vector2(x, y);
}

} // namespace RBX::Render
