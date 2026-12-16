#include "renderlib/G3DFont.h"

#include <G3D/debugAssert.h>
#include <G3D/fileutils.h>
#include <G3D/format.h>
#include <G3D/g3dmath.h>
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <unordered_map>
#include <vector>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace RBX::Render {

#ifdef _WIN32
namespace {

constexpr int kG3DUniAtlasSize = 1024;
constexpr int kG3DUniGlyphPx = 20;
constexpr int kG3DUniPad = 2;

struct G3DUnicodeGlyph
{
	float x0 = 0.0f;
	float y0 = 0.0f;
	float x1 = 0.0f;
	float y1 = 0.0f;
	float w = 0.0f;
	float h = 0.0f;
	float advance = 0.0f;
};

struct G3DUnicodeAtlas
{
	std::shared_ptr<G3DTexture> texture;
	Gpu::Device* boundDevice = nullptr;
	std::vector<uint8_t> pixels;
	std::unordered_map<uint32_t, G3DUnicodeGlyph> glyphs;
	HDC hdc = nullptr;
	HBITMAP hbmp = nullptr;
	HFONT hfont = nullptr;
	uint32_t* dibBits = nullptr;
	int dibW = 64;
	int dibH = 64;
	int cursorX = kG3DUniPad;
	int cursorY = kG3DUniPad;
	int rowH = 0;
	int lineHeight = kG3DUniGlyphPx;
	bool dirty = false;
	bool initialized = false;

	void ensureInit()
	{
		if (initialized) {
			return;
		}
		initialized = true;
		pixels.assign(kG3DUniAtlasSize * kG3DUniAtlasSize, 0);

		hdc = CreateCompatibleDC(nullptr);
		BITMAPINFO bmi{};
		bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
		bmi.bmiHeader.biWidth = dibW;
		bmi.bmiHeader.biHeight = -dibH;
		bmi.bmiHeader.biPlanes = 1;
		bmi.bmiHeader.biBitCount = 32;
		bmi.bmiHeader.biCompression = BI_RGB;
		hbmp = CreateDIBSection(hdc, &bmi, DIB_RGB_COLORS, reinterpret_cast<void**>(&dibBits), nullptr, 0);
		SelectObject(hdc, hbmp);

		hfont = CreateFontW(
			-kG3DUniGlyphPx,
			0,
			0,
			0,
			FW_SEMIBOLD,
			FALSE,
			FALSE,
			FALSE,
			DEFAULT_CHARSET,
			OUT_TT_PRECIS,
			CLIP_DEFAULT_PRECIS,
			ANTIALIASED_QUALITY,
			DEFAULT_PITCH | FF_DONTCARE,
			L"Malgun Gothic"
		);
		SelectObject(hdc, hfont);
		TEXTMETRICW tm{};
		if (GetTextMetricsW(hdc, &tm) && tm.tmHeight > 0) {
			lineHeight = static_cast<int>(tm.tmHeight);
		}
		SetBkMode(hdc, OPAQUE);
		SetBkColor(hdc, RGB(0, 0, 0));
		SetTextColor(hdc, RGB(255, 255, 255));
	}

	void flushTexture(Gpu::Device& device)
	{
		if (texture && boundDevice == &device && !dirty) {
			return;
		}
		const uint8_t* ptr = pixels.data();
		texture = G3DTexture::fromMemory(
			device,
			&ptr,
			Gpu::Format::Alpha8,
			kG3DUniAtlasSize,
			kG3DUniAtlasSize,
			Gpu::Format::Alpha8,
			G3DTexture::DIM_2D,
			{.interpolateMode = G3DTexture::BILINEAR_NO_MIPMAP, .wrapMode = Gpu::Address::Clamp, .maxAnisotropy = 1.0f}
		);
		boundDevice = &device;
		dirty = false;
	}

	const G3DUnicodeGlyph& getGlyph(uint32_t cp)
	{
		ensureInit();
		auto it = glyphs.find(cp);
		if (it != glyphs.end()) {
			return it->second;
		}

		G3DUnicodeGlyph g{};
		if (cp == ' ') {
			SIZE sz{};
			wchar_t sp = L' ';
			GetTextExtentPoint32W(hdc, &sp, 1, &sz);
			g.advance = std::max(6.0f, static_cast<float>(sz.cx));
			g.w = 0.0f;
			g.h = static_cast<float>(lineHeight);
			return glyphs.emplace(cp, g).first->second;
		}

		wchar_t wbuf[2];
		int wlen = 0;
		if (cp <= 0xFFFF) {
			wbuf[0] = static_cast<wchar_t>(cp);
			wlen = 1;
		}
		else {
			uint32_t v = cp - 0x10000;
			wbuf[0] = static_cast<wchar_t>(0xD800 + (v >> 10));
			wbuf[1] = static_cast<wchar_t>(0xDC00 + (v & 0x3FF));
			wlen = 2;
		}

		SIZE sz{};
		GetTextExtentPoint32W(hdc, wbuf, wlen, &sz);
		int gw = std::clamp(static_cast<int>(sz.cx) + 2, 1, dibW - 2);
		int gh = std::clamp(static_cast<int>(sz.cy) + 2, 1, dibH - 2);

		std::memset(dibBits, 0, static_cast<size_t>(dibW * dibH) * sizeof(uint32_t));
		TextOutW(hdc, 1, 1, wbuf, wlen);
		GdiFlush();

		if (cursorX + gw + kG3DUniPad > kG3DUniAtlasSize) {
			cursorX = kG3DUniPad;
			cursorY += rowH + kG3DUniPad;
			rowH = 0;
		}
		if (cursorY + gh + kG3DUniPad > kG3DUniAtlasSize) {
			std::fill(pixels.begin(), pixels.end(), 0);
			glyphs.clear();
			cursorX = kG3DUniPad;
			cursorY = kG3DUniPad;
			rowH = 0;
		}

		for (int py = 0; py < gh; ++py) {
			uint8_t* dstRow = pixels.data() + (cursorY + py) * kG3DUniAtlasSize + cursorX;
			const uint32_t* srcRow = dibBits + py * dibW;
			for (int px = 0; px < gw; ++px) {
				uint32_t c = srcRow[px];
				uint8_t r = static_cast<uint8_t>((c >> 16) & 0xFF);
				uint8_t gr = static_cast<uint8_t>((c >> 8) & 0xFF);
				uint8_t b = static_cast<uint8_t>(c & 0xFF);
				uint8_t raw = std::max({r, gr, b});
				// Lift mid-alpha strokes so small Korean/CJK glyphs stay crisp and legible
				dstRow[px] = (raw > 0)
								 ? static_cast<uint8_t>(std::clamp(std::pow(raw / 255.0f, 0.72f) * 255.0f, 0.0f, 255.0f))
								 : 0;
			}
		}

		g.x0 = static_cast<float>(cursorX);
		g.y0 = static_cast<float>(cursorY);
		g.x1 = static_cast<float>(cursorX + gw);
		g.y1 = static_cast<float>(cursorY + gh);
		g.w = static_cast<float>(gw);
		g.h = static_cast<float>(gh);
		g.advance = static_cast<float>(std::max<LONG>(sz.cx, 1));

		cursorX += gw + kG3DUniPad;
		rowH = std::max(rowH, gh);
		dirty = true;

		return glyphs.emplace(cp, g).first->second;
	}
};

G3DUnicodeAtlas& getG3DUnicodeAtlas()
{
	// Immortal singleton: avoids destroying G3DTexture/Vulkan handles after Gpu::Device teardown on exit.
	static G3DUnicodeAtlas* atlas = new G3DUnicodeAtlas();
	return *atlas;
}

bool g3dHasNonAscii(const std::string& s)
{
	for (unsigned char c : s) {
		if (c >= 0x80) {
			return true;
		}
	}
	return false;
}

std::vector<uint32_t> g3dDecodeUtf8(const std::string& s)
{
	std::vector<uint32_t> out;
	out.reserve(s.size());
	const size_t n = s.size();
	size_t i = 0;
	while (i < n) {
		unsigned char c = static_cast<unsigned char>(s[i]);
		if (c < 0x80) {
			out.push_back(c);
			i += 1;
		}
		else if ((c & 0xE0) == 0xC0 && i + 1 < n) {
			uint32_t cp = ((c & 0x1F) << 6) | (static_cast<unsigned char>(s[i + 1]) & 0x3F);
			out.push_back(cp);
			i += 2;
		}
		else if ((c & 0xF0) == 0xE0 && i + 2 < n) {
			uint32_t cp = ((c & 0x0F) << 12) |
				((static_cast<unsigned char>(s[i + 1]) & 0x3F) << 6) |
				(static_cast<unsigned char>(s[i + 2]) & 0x3F);
			out.push_back(cp);
			i += 3;
		}
		else if ((c & 0xF8) == 0xF0 && i + 3 < n) {
			uint32_t cp = ((c & 0x07) << 18) |
				((static_cast<unsigned char>(s[i + 1]) & 0x3F) << 12) |
				((static_cast<unsigned char>(s[i + 2]) & 0x3F) << 6) |
				(static_cast<unsigned char>(s[i + 3]) & 0x3F);
			out.push_back(cp);
			i += 4;
		}
		else {
			i += 1;
		}
	}
	return out;
}

} // namespace
#endif

std::shared_ptr<G3DFont> G3DFont::fromFile(Gpu::Device& device, const std::string& filename)
{
	if (!G3D::fileExists(filename)) {
		debugAssertM(false, G3D::format("Could not load font: %s", filename.c_str()));
		return nullptr;
	}

	G3D::BinaryInput b(filename, G3D::G3D_LITTLE_ENDIAN, true);
	return std::shared_ptr<G3DFont>(new G3DFont(device, b));
}

G3DFont::G3DFont(Gpu::Device& device, G3D::BinaryInput& b) : gpuDevice(&device)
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

#ifdef _WIN32
	if (gpuDevice && g3dHasNonAscii(s)) {
		G3DUnicodeAtlas& atlas = getG3DUnicodeAtlas();
		auto cps = g3dDecodeUtf8(s);
		const G3D::Vector2 bounds = get2DStringBounds(s, size, spacing);
		switch (xalign) {
		case XALIGN_RIGHT:
			x -= bounds.x;
			break;
		case XALIGN_CENTER:
			x -= bounds.x / 2.0f;
			break;
		default:
			break;
		}
		switch (yalign) {
		case YALIGN_CENTER:
			y -= h / 2.0f;
			break;
		case YALIGN_BASELINE:
			y -= h * 0.8f;
			break;
		case YALIGN_BOTTOM:
			y -= h;
			break;
		default:
			break;
		}

		std::vector<G3DUnicodeGlyph> glyphs;
		glyphs.reserve(cps.size());
		int visibleCount = 0;
		for (uint32_t cp : cps) {
			const G3DUnicodeGlyph& g = atlas.getGlyph(cp);
			glyphs.push_back(g);
			if (g.w > 0.0f) {
				visibleCount++;
			}
		}
		if (visibleCount == 0) {
			return G3D::Vector2(0, h);
		}
		atlas.flushTexture(*gpuDevice);

		float scale = static_cast<float>(size * 1.22) / static_cast<float>(atlas.lineHeight);
		float m[] = {1.0f / kG3DUniAtlasSize, 0, 0, 0, 0, 1.0f / kG3DUniAtlasSize, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};

		renderDevice->pushState();
		renderDevice->disableLighting();
		renderDevice->setTextureMatrix(0, m);
		renderDevice->setTexture(0, atlas.texture);
		renderDevice->setTextureCombineMode(0, G3DRenderDevice::TEX_MODULATE);
		renderDevice->setBlendFunc(G3DRenderDevice::BLEND_SRC_ALPHA, G3DRenderDevice::BLEND_ONE_MINUS_SRC_ALPHA);
		renderDevice->setAlphaTest(G3DRenderDevice::ALPHA_GEQUAL, 1 / 255.0);

		const float b = renderDevice->getBrightScale();
		std::vector<G3D::Vector2> array(visibleCount * 8);
		int idx = 0;
		float curX = x;
		for (const G3DUnicodeGlyph& g : glyphs) {
			if (g.w > 0.0f) {
				float gw = g.w * scale;
				float gh = g.h * scale;
				float gx = std::round(curX);
				float gy = std::round(y + (static_cast<float>(h) - gh) * 0.55f);
				array[idx++] = G3D::Vector2(g.x0, g.y0);
				array[idx++] = G3D::Vector2(gx, gy);
				array[idx++] = G3D::Vector2(g.x0, g.y1);
				array[idx++] = G3D::Vector2(gx, gy + gh);
				array[idx++] = G3D::Vector2(g.x1, g.y1);
				array[idx++] = G3D::Vector2(gx + gw, gy + gh);
				array[idx++] = G3D::Vector2(g.x1, g.y0);
				array[idx++] = G3D::Vector2(gx + gw, gy);
			}
			curX += g.advance * scale;
		}

		int N = visibleCount * 4;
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
					drawArrays(static_cast<float>(dx), static_cast<float>(dy));
				}
			}
		}
		renderDevice->setColor(G3D::Color4(color.r * b, color.g * b, color.b * b, color.a));
		drawArrays(0, 0);
		renderDevice->popState();
		return bounds;
	}
#endif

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
	double h = size * 1.5;
#ifdef _WIN32
	if (g3dHasNonAscii(s)) {
		G3DUnicodeAtlas& atlas = getG3DUnicodeAtlas();
		atlas.ensureInit();
		auto cps = g3dDecodeUtf8(s);
		double scale = (size * 1.22) / static_cast<double>(atlas.lineHeight);
		double width = 0.0;
		for (uint32_t cp : cps) {
			const G3DUnicodeGlyph& g = atlas.getGlyph(cp);
			width += g.advance * scale;
		}
		return G3D::Vector2(static_cast<float>(width), static_cast<float>(h));
	}
#endif
	int n = (int) s.length();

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
