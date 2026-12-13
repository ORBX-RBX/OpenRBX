#include "renderlib/G3DTexture.h"

#include <G3D/Log.h>
#include <G3D/debugAssert.h>
#include <G3D/format.h>
#include <G3D/g3dmath.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <span>
#include <string>
#include <vector>

namespace RBX::Render {

void G3DTexture::scaleImage(
	int components, int widthin, int heightin, const uint8_t* datain, int widthout, int heightout, uint8_t* dataout
)
{
	float convy = (float) heightin / heightout;
	float convx = (float) widthin / widthout;
	float halfconvx = convx / 2;
	float halfconvy = convy / 2;

	for (int i = 0; i < heightout; i++) {
		float y = convy * (i + 0.5);
		float highy;
		float lowy;

		if (heightin > heightout) {
			highy = y + halfconvy;
			lowy = y - halfconvy;
		}
		else {
			highy = y + 0.5;
			lowy = y - 0.5;
		}

		for (int j = 0; j < widthout; j++) {
			float x = convx * (j + 0.5);
			float highx;
			float lowx;

			if (widthin > widthout) {
				highx = x + halfconvx;
				lowx = x - halfconvx;
			}
			else {
				highx = x + 0.5;
				lowx = x - 0.5;
			}

			float totals[4] = {0.0f, 0.0f, 0.0f, 0.0f};
			float area = 0.0f;

			y = lowy;
			int yint = (int) floor(y);

			while (y < highy) {
				int yindex = (yint + heightin) % heightin;
				float ypercent;

				if (highy < yint + 1) {
					ypercent = highy - y;
				}
				else {
					ypercent = yint + 1 - y;
				}

				x = lowx;
				int xint = (int) floor(x);

				while (x < highx) {
					int xindex = (xint + widthin) % widthin;
					float xpercent;

					if (highx < xint + 1) {
						xpercent = highx - x;
					}
					else {
						xpercent = xint + 1 - x;
					}

					float percent = xpercent * ypercent;
					area += percent;
					int temp = (xindex + (yindex * widthin)) * components;

					for (int k = 0; k < components; k++) {
						totals[k] += (datain[temp + k] * 257) * percent;
					}

					xint++;
					x = xint;
				}

				yint++;
				y = yint;
			}

			int temp = (j + (i * widthout)) * components;

			for (int k = 0; k < components; k++) {
				uint16_t value = (totals[k] + 0.5) / area;
				dataout[temp + k] = value >> 8;
			}
		}
	}
}

namespace {

std::atomic<size_t> sizeOfAllTextures = 0;

const char* cubeMapString[] = {"ft", "bk", "up", "dn", "rt", "lf"};

const uint8_t white[3] = {255, 255, 255};
const uint8_t* const whiteFaces[6] = {white, white, white, white, white, white};

int bytesPerTexel(Gpu::Format format)
{
	switch (format) {
	case Gpu::Format::Rgb8:
		return 3;
	case Gpu::Format::Rgba8:
		return 4;
	default:
		return 1;
	}
}

void convertTexels(Gpu::Format bytesFormat, const uint8_t* bytes, Gpu::Format format, size_t count, uint8_t* data)
{
	if (bytesPerTexel(format) == 1) {
		debugAssert(bytesFormat == format);
		std::copy(bytes, bytes + count, data);
		return;
	}

	switch (bytesFormat) {
	case Gpu::Format::Rgba8:
		std::copy(bytes, bytes + count * 4, data);
		break;
	case Gpu::Format::Rgb8:
		for (size_t i = 0; i < count; i++) {
			data[i * 4] = bytes[i * 3];
			data[i * 4 + 1] = bytes[i * 3 + 1];
			data[i * 4 + 2] = bytes[i * 3 + 2];
			data[i * 4 + 3] = 255;
		}
		break;
	default:
		debugAssert(bytesFormat == Gpu::Format::Luminance8);
		for (size_t i = 0; i < count; i++) {
			data[i * 4] = bytes[i];
			data[i * 4 + 1] = bytes[i];
			data[i * 4 + 2] = bytes[i];
			data[i * 4 + 3] = 255;
		}
		break;
	}
}

void halveImage(int components, int width, int height, const uint8_t* datain, uint8_t* dataout)
{
	int stepX = width > 1 ? components : 0;
	int stepY = height > 1 ? width * components : 0;
	int newwidth = std::max(1, width / 2);
	int newheight = std::max(1, height / 2);

	for (int i = 0; i < newheight; i++) {
		const uint8_t* row = datain + (size_t) (height > 1 ? i * 2 : 0) * width * components;

		for (int j = 0; j < newwidth; j++) {
			const uint8_t* texel = row + (size_t) (width > 1 ? j * 2 : 0) * components;

			for (int k = 0; k < components; k++) {
				*dataout++ = (texel[k] + texel[stepX + k] + texel[stepY + k] + texel[stepY + stepX + k] + 2) / 4;
			}
		}
	}
}

uint32_t appendMipMaps(std::vector<uint8_t>& data, int width, int height, int components)
{
	uint32_t levels = 1;
	size_t source = 0;

	while (width > 1 || height > 1) {
		int nextWidth = std::max(1, width / 2);
		int nextHeight = std::max(1, height / 2);
		size_t target = data.size();

		data.resize(target + (size_t) nextWidth * nextHeight * components);
		halveImage(components, width, height, data.data() + source, data.data() + target);

		source = target;
		width = nextWidth;
		height = nextHeight;
		levels++;
	}

	return levels;
}

} // namespace

G3DTexture::G3DTexture(
	Gpu::Device& device,
	std::span<const uint8_t* const> faces,
	Gpu::Format bytesFormat,
	int width,
	int height,
	Gpu::Format format,
	const Settings& settings
)
	: device(device), width(width), height(height), format(format), interpolate(settings.interpolateMode),
	  dimension(faces.size() == 6 ? DIM_CUBE_MAP : DIM_2D)
{
	size_t count = (size_t) width * height;
	int components = bytesPerTexel(format) == 1 ? 1 : 4;
	std::vector<uint8_t> pixels;

	switch (settings.interpolateMode) {
	case TRILINEAR_MIPMAP:
		sampler.mip = Gpu::MipFilter::Linear;
		break;
	case BILINEAR_MIPMAP:
		sampler.mip = Gpu::MipFilter::Nearest;
		break;
	case NEAREST_MIPMAP:
		sampler.minify = Gpu::Filter::Nearest;
		sampler.magnify = Gpu::Filter::Nearest;
		sampler.mip = Gpu::MipFilter::Nearest;
		break;
	case BILINEAR_NO_MIPMAP:
		break;
	case NEAREST_NO_MIPMAP:
	case NO_INTERPOLATION:
		sampler.minify = Gpu::Filter::Nearest;
		sampler.magnify = Gpu::Filter::Nearest;
		break;
	}

	Gpu::TextureDesc textureDesc;
	textureDesc.width = width;
	textureDesc.height = height;
	textureDesc.cube = dimension == DIM_CUBE_MAP;
	textureDesc.format = format;

	for (const uint8_t* face : faces) {
		std::vector<uint8_t> data(count * components);
		convertTexels(bytesFormat, face, format, count, data.data());

		if (sampler.mip != Gpu::MipFilter::None) {
			textureDesc.levels = appendMipMaps(data, width, height, components);
		}

		pixels.insert(pixels.end(), data.begin(), data.end());
	}

	texture = device.createTexture(textureDesc, std::as_bytes(std::span(pixels)));

	sampler.addressU = settings.wrapMode;
	sampler.addressV = settings.wrapMode;
	sampler.border = opaque() ? Gpu::Border::OpaqueBlack : Gpu::Border::Transparent;
	sampler.anisotropy = settings.maxAnisotropy;

	sizeOfAllTextures += sizeInMemory();
}

G3DTexture::G3DTexture(const G3DTexture& source, Gpu::Texture texture)
	: device(source.device), texture(texture), sampler(source.sampler), width(source.width), height(source.height),
	  format(Gpu::Format::Alpha8), interpolate(source.interpolate), dimension(DIM_2D), source(source.shared_from_this())
{
	sizeOfAllTextures += sizeInMemory();
}

G3DTexture::~G3DTexture()
{
	sizeOfAllTextures -= sizeInMemory();
	device.destroy(texture);
}

size_t G3DTexture::sizeOfAllTexturesInMemory()
{
	return sizeOfAllTextures;
}

void G3DTexture::splitFilenameAtWildCard(
	const std::string& filename, std::string& filenameBeforeWildCard, std::string& filenameAfterWildCard
)
{
	const std::string splitter = "*";

	size_t i = filename.rfind(splitter);

	if (i != std::string::npos) {
		filenameBeforeWildCard = filename.substr(0, i);
		filenameAfterWildCard = filename.substr(i + 1, filename.size() - i - splitter.length());
	}
	else {
		throw G3D::GImage::Error(
			"Cube map filenames must contain \"*\" as a "
			"placeholder for up/lf/rt/bk/ft/dn",
			filename
		);
	}
}

std::shared_ptr<G3DTexture> G3DTexture::fromFile(
	Gpu::Device& device,
	const std::string& filename,
	std::optional<Gpu::Format> desiredFormat,
	Dimension dimension,
	const Settings& settings
)
{
	std::string f[6];
	f[0] = filename;

	return fromFile(device, f, desiredFormat, dimension, settings);
}

std::shared_ptr<G3DTexture> G3DTexture::fromFile(
	Gpu::Device& device,
	const std::string filename[6],
	std::optional<Gpu::Format> desiredFormat,
	Dimension dimension,
	const Settings& settings
)
{
	std::string realFilename[6];

	const int numFaces = dimension == DIM_CUBE_MAP ? 6 : 1;

	if (numFaces == 6) {
		if (filename[1] == "") {
			std::string filenameBase;
			std::string filenameExt;
			splitFilenameAtWildCard(filename[0], filenameBase, filenameExt);

			for (int f = 0; f < 6; ++f) {
				realFilename[f] = filenameBase + cubeMapString[f] + filenameExt;
			}
		}
		else {
			realFilename[0] = filename[0];

			for (int f = 1; f < 6; ++f) {
				debugAssert(filename[f] != "");
				realFilename[f] = filename[f];
			}
		}
	}
	else {
		debugAssertM(filename[1] == "", "Can't specify more than one filename unless loading a cube map");
		realFilename[0] = filename[0];
	}

	G3D::GImage image[6];
	Gpu::Format format = Gpu::Format::Luminance8;

	for (int f = 0; f < numFaces; ++f) {
		image[f].load(realFilename[f]);

		if (image[f].channels == 4) {
			format = Gpu::Format::Rgba8;
		}
		else if (image[f].channels == 3 && format == Gpu::Format::Luminance8) {
			format = Gpu::Format::Rgb8;
		}
	}

	const uint8_t* array[6];

	for (int f = 0; f < numFaces; ++f) {
		if (image[f].width != image[0].width || image[f].height != image[0].height) {
			return fromMemory(device, whiteFaces, Gpu::Format::Rgb8, 1, 1, desiredFormat, dimension, settings);
		}

		if (format != Gpu::Format::Luminance8 && image[f].channels == 1) {
			image[f].convertToRGB();
		}

		if (format == Gpu::Format::Rgba8 && image[f].channels == 3) {
			image[f].convertToRGBA();
		}

		array[f] = image[f].byte();
	}

	return fromMemory(device, array, format, image[0].width, image[0].height, desiredFormat, dimension, settings);
}

std::shared_ptr<G3DTexture> G3DTexture::fromTwoFiles(
	Gpu::Device& device,
	const std::string& filename,
	const std::string& alphaFilename,
	Gpu::Format desiredFormat,
	const Settings& settings
)
{
	std::shared_ptr<G3DTexture> t;

	try {
		G3D::GImage color(filename);
		G3D::GImage alpha(alphaFilename);
		std::vector<uint8_t> composed;
		uint8_t* data = nullptr;

		if (color.channels == 4) {
			data = color.byte();

			for (int i = 0; i < color.width * color.height; ++i) {
				data[i * 4 + 3] = alpha.byte()[i * alpha.channels];
			}
		}
		else {
			debugAssert(color.channels == 3);
			composed.resize((size_t) color.width * color.height * 4);
			data = composed.data();

			for (int i = 0; i < color.width * color.height; ++i) {
				data[i * 4 + 0] = color.byte()[i * 3 + 0];
				data[i * 4 + 1] = color.byte()[i * 3 + 1];
				data[i * 4 + 2] = color.byte()[i * 3 + 2];
				data[i * 4 + 3] = alpha.byte()[i * alpha.channels];
			}
		}

		const uint8_t* array[1] = {data};
		t = fromMemory(device, array, Gpu::Format::Rgba8, color.width, color.height, desiredFormat, DIM_2D, settings);
	}
	catch (const G3D::GImage::Error& e) {
		G3D::Log::common()->printf(
			"\n**************************\n\n"
			"Loading \"%s\" failed. %s\n",
			e.filename.c_str(),
			e.reason.c_str()
		);
	}

	return t;
}

std::shared_ptr<G3DTexture> G3DTexture::fromMemory(
	Gpu::Device& device,
	const uint8_t* const* bytes,
	Gpu::Format bytesFormat,
	int width,
	int height,
	std::optional<Gpu::Format> desiredFormat,
	Dimension dimension,
	const Settings& settings
)
{
	const Gpu::Format format = desiredFormat.value_or(bytesFormat);
	const int numFaces = dimension == DIM_CUBE_MAP ? 6 : 1;
	const int textureWidth = G3D::ceilPow2(width);
	const int textureHeight = G3D::ceilPow2(height);

	if (numFaces == 6 && textureWidth != textureHeight) {
		return fromMemory(device, whiteFaces, Gpu::Format::Rgb8, 1, 1, desiredFormat, dimension, settings);
	}

	const int components = bytesPerTexel(bytesFormat);
	std::vector<uint8_t> scaled[6];
	const uint8_t* faces[6];

	for (int f = 0; f < numFaces; ++f) {
		faces[f] = bytes[f];

		if (textureWidth != width || textureHeight != height) {
			scaled[f].resize((size_t) textureWidth * textureHeight * components);
			scaleImage(components, width, height, bytes[f], textureWidth, textureHeight, scaled[f].data());
			faces[f] = scaled[f].data();
		}
	}

	return std::shared_ptr<G3DTexture>(
		new G3DTexture(device, std::span(faces, numFaces), bytesFormat, textureWidth, textureHeight, format, settings)
	);
}

std::shared_ptr<G3DTexture> G3DTexture::fromGImage(
	Gpu::Device& device, const G3D::GImage& image, std::optional<Gpu::Format> desiredFormat, const Settings& settings
)
{
	Gpu::Format format = Gpu::Format::Rgb8;

	switch (image.channels) {
	case 4:
		format = Gpu::Format::Rgba8;
		break;
	case 3:
		format = Gpu::Format::Rgb8;
		break;
	case 1:
		format = Gpu::Format::Luminance8;
		break;
	default:
		alwaysAssertM(false, G3D::format("GImage has an unexpected number of channels (%d)", image.channels));
	}

	const uint8_t* array[1] = {image.byte()};

	return fromMemory(device, array, format, image.width, image.height, desiredFormat, DIM_2D, settings);
}

std::shared_ptr<G3DTexture> G3DTexture::createEmpty(Gpu::Device& device, int width, int height)
{
	std::vector<uint8_t> data((size_t) width * height * 4);
	const uint8_t* bytes[1] = {data.data()};

	return fromMemory(device, bytes, Gpu::Format::Rgba8, width, height, Gpu::Format::Rgba8, DIM_2D, Settings());
}

size_t G3DTexture::sizeInMemory() const
{
	int base = width * height * bytesPerTexel(format);
	int total = 0;

	if (interpolate == TRILINEAR_MIPMAP) {
		int w = width;
		int h = height;

		while (w > 2 && h > 2) {
			total += base;
			base /= 4;
			w /= 2;
			h /= 2;
		}
	}
	else {
		total = base;
	}

	if (dimension == DIM_CUBE_MAP) {
		total *= 6;
	}

	return total;
}

std::shared_ptr<G3DTexture> G3DTexture::alphaOnlyVersion() const
{
	if (opaque()) {
		return nullptr;
	}

	return std::shared_ptr<G3DTexture>(new G3DTexture(*this, device.createAlphaTexture(texture)));
}

} // namespace RBX::Render
