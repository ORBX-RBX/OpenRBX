#include "appdraw/RbxFont.h"

#include "appdraw/VisualEngine.h"

#include <G3D/fileutils.h>
#include <G3D/g3dmath.h>
#include <OgreDataStream.h>
#include <OgreTextureManager.h>
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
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

namespace Ogre {

#ifdef _WIN32
namespace {

constexpr int kUniAtlasSize = 1024;
constexpr int kUniGlyphPx = 20;
constexpr int kUniPad = 2;

struct UnicodeGlyph
{
	float u0 = 0.0f;
	float v0 = 0.0f;
	float u1 = 0.0f;
	float v1 = 0.0f;
	float w = 0.0f;
	float h = 0.0f;
	float advance = 0.0f;
};

struct UnicodeAtlas
{
	TexturePtr texture;
	std::vector<uint8_t> pixels;
	std::unordered_map<uint32_t, UnicodeGlyph> glyphs;
	HDC hdc = nullptr;
	HBITMAP hbmp = nullptr;
	HFONT hfont = nullptr;
	uint32_t* dibBits = nullptr;
	int dibW = 64;
	int dibH = 64;
	int cursorX = kUniPad;
	int cursorY = kUniPad;
	int rowH = 0;
	int lineHeight = kUniGlyphPx;
	bool dirty = false;
	bool initialized = false;

	void ensureInit()
	{
		if (initialized) {
			return;
		}
		initialized = true;
		pixels.assign(kUniAtlasSize * kUniAtlasSize, 0);

		hdc = CreateCompatibleDC(nullptr);
		BITMAPINFO bmi{};
		bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
		bmi.bmiHeader.biWidth = dibW;
		bmi.bmiHeader.biHeight = -dibH; // top-down
		bmi.bmiHeader.biPlanes = 1;
		bmi.bmiHeader.biBitCount = 32;
		bmi.bmiHeader.biCompression = BI_RGB;
		hbmp = CreateDIBSection(hdc, &bmi, DIB_RGB_COLORS, reinterpret_cast<void**>(&dibBits), nullptr, 0);
		SelectObject(hdc, hbmp);

		// Malgun Gothic has crisp Korean + Latin + CJK metrics and triggers Win32 font linking for Japanese/Chinese/Cyrillic/etc.
		hfont = CreateFontW(
			-kUniGlyphPx,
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

	void ensureTexture()
	{
		if (!texture.isNull()) {
			return;
		}
		texture = TextureManager::getSingleton().create("VentusUnicodeAtlas", "General");
		DataStreamPtr stream(new MemoryDataStream(pixels.data(), pixels.size()));
		texture->loadRawData(stream, kUniAtlasSize, kUniAtlasSize, PF_A8);
		dirty = false;
	}

	void flushTexture()
	{
		ensureTexture();
		if (!dirty) {
			return;
		}
		texture->unload();
		DataStreamPtr stream(new MemoryDataStream(pixels.data(), pixels.size()));
		texture->loadRawData(stream, kUniAtlasSize, kUniAtlasSize, PF_A8);
		dirty = false;
	}

	const UnicodeGlyph& getGlyph(uint32_t cp)
	{
		ensureInit();
		auto it = glyphs.find(cp);
		if (it != glyphs.end()) {
			return it->second;
		}

		UnicodeGlyph g{};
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

		if (cursorX + gw + kUniPad > kUniAtlasSize) {
			cursorX = kUniPad;
			cursorY += rowH + kUniPad;
			rowH = 0;
		}
		if (cursorY + gh + kUniPad > kUniAtlasSize) {
			// Atlas full: reset shelf
			std::fill(pixels.begin(), pixels.end(), 0);
			glyphs.clear();
			cursorX = kUniPad;
			cursorY = kUniPad;
			rowH = 0;
		}

		for (int py = 0; py < gh; ++py) {
			uint8_t* dstRow = pixels.data() + (cursorY + py) * kUniAtlasSize + cursorX;
			const uint32_t* srcRow = dibBits + py * dibW;
			for (int px = 0; px < gw; ++px) {
				uint32_t c = srcRow[px];
				uint8_t r = static_cast<uint8_t>((c >> 16) & 0xFF);
				uint8_t gr = static_cast<uint8_t>((c >> 8) & 0xFF);
				uint8_t b = static_cast<uint8_t>(c & 0xFF);
				uint8_t raw = std::max({r, gr, b});
				dstRow[px] = (raw > 0)
								 ? static_cast<uint8_t>(std::clamp(std::pow(raw / 255.0f, 0.72f) * 255.0f, 0.0f, 255.0f))
								 : 0;
			}
		}

		g.u0 = static_cast<float>(cursorX) / kUniAtlasSize;
		g.v0 = static_cast<float>(cursorY) / kUniAtlasSize;
		g.u1 = static_cast<float>(cursorX + gw) / kUniAtlasSize;
		g.v1 = static_cast<float>(cursorY + gh) / kUniAtlasSize;
		g.w = static_cast<float>(gw);
		g.h = static_cast<float>(gh);
		g.advance = static_cast<float>(std::max<LONG>(sz.cx, 1));

		cursorX += gw + kUniPad;
		rowH = std::max(rowH, gh);
		dirty = true;

		return glyphs.emplace(cp, g).first->second;
	}
};

UnicodeAtlas& getUnicodeAtlas()
{
	// Immortal singleton: avoids releasing Ogre::TexturePtr after Ogre::Root/TextureManager shutdown on exit.
	static UnicodeAtlas* atlas = new UnicodeAtlas();
	return *atlas;
}

bool hasNonAscii(const std::string& s)
{
	for (unsigned char c : s) {
		if (c >= 0x80) {
			return true;
		}
	}
	return false;
}

std::vector<uint32_t> decodeUtf8(const std::string& s)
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

Vector2 RbxFont::computePackedArray(
	const std::string& s, double x, double y, double width, double height, RBX::Adorn::Spacing spacing, Vector2* quads
)
{
	unsigned int length = s.size();
	double scaleX = width / m_charWidth;
	float scaleY = height / m_charHeight;
	float advance = m_subWidth['M'] * 0.85f * scaleX;
	for (unsigned int i = 0; i < length; i++) {
		char c = s[i] & 0x7f;
		if (c != ' ') {
			int row = c >> 4;
			int col = c & 0xf;
			float offset =
				spacing == RBX::Adorn::PROPORTIONAL_SPACING ? (m_charWidth - m_subWidth[c]) * scaleX * 0.5 : 0.0f;
			float left = x - offset;
			quads->x = m_charWidth * col;
			quads->y = m_charHeight * row + 1;
			quads++;
			quads->x = left;
			quads->y = scaleY + y;
			quads++;
			quads->x = m_charWidth * col;
			quads->y = m_charHeight * (row + 1) - 2;
			quads++;
			quads->x = left;
			quads->y = y + height - scaleY;
			quads++;
			float right = left + width;
			quads->x = m_charWidth * (col + 1) - 1;
			quads->y = m_charHeight * (row + 1) - 2;
			quads++;
			quads->x = right;
			quads->y = y + height - scaleY;
			quads++;
			quads->x = m_charWidth * (col + 1) - 1;
			quads->y = m_charHeight * row + 1;
			quads++;
			quads->x = right;
			quads->y = scaleY + y;
			quads++;
		}
		x += spacing == RBX::Adorn::PROPORTIONAL_SPACING ? m_subWidth[c] * scaleX : advance;
	}
	return Vector2(x - 0.0, height);
}

Vector2 RbxFont::get2DStringBounds(const std::string& s, double size, RBX::Adorn::Spacing spacing)
{
	double height = size * 1.5;
#ifdef _WIN32
	if (hasNonAscii(s)) {
		UnicodeAtlas& atlas = getUnicodeAtlas();
		atlas.ensureInit();
		auto cps = decodeUtf8(s);
		double scale = (size * 1.18) / static_cast<double>(atlas.lineHeight);
		double width = 0.0;
		for (uint32_t cp : cps) {
			const UnicodeGlyph& g = atlas.getGlyph(cp);
			width += g.advance * scale;
		}
		return Vector2(static_cast<float>(width), static_cast<float>(height));
	}
#endif
	double scale = m_charWidth * height / m_charHeight / m_charWidth;
	double width = 0.0;
	int length = s.size();
	if (spacing == RBX::Adorn::PROPORTIONAL_SPACING) {
		for (int i = 0; i < length; i++) {
			width += m_subWidth[s[i] & 0x7f] * scale;
		}
	}
	else {
		width = m_subWidth['M'] * length * 0.85 * scale;
	}
	return Vector2(width, height);
}

Vector2 RbxFont::draw2D(
	VisualEngine* engine,
	const std::string& s,
	const Vector2& position,
	double size,
	const G3D::Color4& color,
	const G3D::Color4& outline,
	RBX::Adorn::XAlign xAlign,
	RBX::Adorn::YAlign yAlign,
	RBX::Adorn::Spacing spacing
)
{
	float x = position.x;
	float y = position.y;
	float height = size * 1.5;
	float width = m_charWidth * height / m_charHeight;
#ifdef _WIN32
	if (hasNonAscii(s)) {
		UnicodeAtlas& atlas = getUnicodeAtlas();
		atlas.ensureInit();
		auto cps = decodeUtf8(s);
		float scale = static_cast<float>(size * 1.18) / static_cast<float>(atlas.lineHeight);
		Vector2 bounds = get2DStringBounds(s, size, spacing);
		switch (xAlign) {
		case RBX::Adorn::XALIGN_RIGHT:
			x -= bounds.x;
			break;
		case RBX::Adorn::XALIGN_CENTER:
			x -= bounds.x * 0.5f;
			break;
		}
		switch (yAlign) {
		case RBX::Adorn::YALIGN_TOP:
			y -= height;
			break;
		case RBX::Adorn::YALIGN_BASELINE:
			y -= height * 0.8f;
			break;
		case RBX::Adorn::YALIGN_CENTER:
			y -= height * 0.5f;
			break;
		}
		// Ensure all glyphs are rasterized before flushing texture once
		std::vector<UnicodeGlyph> glyphs;
		glyphs.reserve(cps.size());
		for (uint32_t cp : cps) {
			glyphs.push_back(atlas.getGlyph(cp));
		}
		atlas.flushTexture();

		TwoDManager* twoDManager = engine->m_twoDManager;
		const std::string& texName = atlas.texture->getName();

		auto drawPass = [&](const G3D::Color4& col, float ox, float oy) {
			float curX = x + ox;
			for (const UnicodeGlyph& g : glyphs) {
				if (g.w > 0.0f) {
					float gw = g.w * scale;
					float gh = g.h * scale;
					float gx = std::round(curX);
					float gy = std::round(y + (height - gh) * 0.5f + oy);
					twoDManager->spriteBltFull(
						texName,
						col,
						gx,
						gy,
						gx + gw,
						gy + gh,
						g.u0,
						g.v1,
						g.u1,
						g.v0
					);
				}
				curX += g.advance * scale;
			}
		};

		if (0.05f < outline.a) {
			for (int dy = -1; dy <= 1; dy += 2) {
				for (int dx = -1; dx <= 1; dx += 2) {
					drawPass(outline, static_cast<float>(dx), static_cast<float>(dy));
				}
			}
		}
		drawPass(color, 0.0f, 0.0f);
		return bounds;
	}
#endif
	switch (xAlign) {
	case RBX::Adorn::XALIGN_RIGHT:
		x -= get2DStringBounds(s, size, spacing).x;
		break;
	case RBX::Adorn::XALIGN_CENTER:
		x -= get2DStringBounds(s, size, spacing).x * 0.5;
		break;
	}
	switch (yAlign) {
	case RBX::Adorn::YALIGN_TOP:
		y -= height;
		break;
	case RBX::Adorn::YALIGN_BASELINE:
		y -= m_baseline * height / m_charHeight;
		break;
	case RBX::Adorn::YALIGN_CENTER:
		y -= height * 0.5;
		break;
	}
	int count = 0;
	for (unsigned int i = 0; i < s.size(); i++) {
		count += s[i] % 128 != ' ';
	}
	if (count == 0) {
		return Vector2(0.0f, height);
	}
	Vector2* quads = (Vector2*) malloc(count * 64);
	Vector2 extent;
	extent = computePackedArray(s, x, y, width, height, spacing, quads);
	TwoDManager* twoDManager = engine->m_twoDManager;
	int texWidth = m_texture->getWidth();
	int texHeight = m_texture->getHeight();
	if (0.05f < outline.a) {
		for (int dy = -1; dy <= 1; dy += 2) {
			for (int dx = -1; dx <= 1; dx += 2) {
				if (dx != 0 || dy != 0) {
					Vector2* quad = quads;
					for (int i = 0; i < count; i++) {
						twoDManager->spriteBltFull(
							m_texture->getName(),
							outline,
							quad[1].x + dx,
							quad[1].y + dy,
							quad[5].x + dx,
							quad[5].y + dy,
							quad[0].x / texWidth,
							quad[4].y / texHeight,
							quad[4].x / texWidth,
							quad[0].y / texHeight
						);
						quad += 8;
					}
				}
			}
		}
	}
	Vector2* quad = quads;
	for (int i = 0; i < count; i++) {
		twoDManager->spriteBltFull(
			m_texture->getName(),
			color,
			quad[1].x,
			quad[1].y,
			quad[5].x,
			quad[5].y,
			quad[0].x / texWidth,
			quad[4].y / texHeight,
			quad[4].x / texWidth,
			quad[0].y / texHeight
		);
		quad += 8;
	}
	free(quads);
	return extent;
}

int fontTextureCount;

RbxFont::RbxFont(const std::string& filename, G3D::BinaryInput& in)
{
	in.readUInt32();
	for (int i = 0; i < 128; i++) {
		m_subWidth[i] = in.readUInt16();
	}
	m_baseline = in.readUInt16();
	int texWidth = in.readUInt16();
	m_charWidth = texWidth / 16;
	m_charHeight = texWidth / 16;
	int width = G3D::ceilPow2(m_charWidth * 16);
	int height = G3D::ceilPow2(m_charHeight * 8);
	const uint8* data = in.getCArray() + in.getPosition();
	char name[8];
	snprintf(name, 8, "ft%d", fontTextureCount++);
	m_texture = TextureManager::getSingleton().create(name, "General");
	DataStreamPtr stream(new MemoryDataStream((void*) data, width * height));
	m_texture->loadRawData(stream, width, height, PF_A8);
}

SharedPtr<RbxFont> RbxFont::fromFile(const std::string& filename)
{
	if (!G3D::fileExists(filename)) {
		return SharedPtr<RbxFont>();
	}
	G3D::BinaryInput in(filename, G3D::G3D_LITTLE_ENDIAN, true);
	return SharedPtr<RbxFont>(new RbxFont(filename, in));
}

} // namespace Ogre
