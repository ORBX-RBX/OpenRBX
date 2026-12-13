#include "renderlibnew/OgreTexture.h"

#include "renderlibnew/OgreHardwarePixelBuffer.h"
#include "renderlibnew/OgreRenderSystem.h"

#include <OgreException.h>
#include <OgreImage.h>
#include <OgreLogManager.h>
#include <OgreResourceGroupManager.h>
#include <OgreStringConverter.h>
#include <algorithm>
#include <bit>
#include <cstdint>
#include <cstring>

namespace RBX::Render {

namespace {

void expand(const Ogre::PixelBox& source, std::byte* destination)
{
	const size_t width = source.getWidth();
	const size_t height = source.getHeight();
	const size_t elementBytes = Ogre::PixelUtil::getNumElemBytes(source.format);
	const auto* rows = static_cast<const Ogre::uint8*>(source.data);

	for (size_t y = 0; y < height; y++) {
		const Ogre::uint8* in = rows + y * source.rowPitch * elementBytes;
		for (size_t x = 0; x < width; x++, in += elementBytes, destination += 4) {
			Ogre::uint8 r = 0;
			Ogre::uint8 g = 0;
			Ogre::uint8 b = 0;
			Ogre::uint8 a = 255;
			switch (source.format) {
			case Ogre::PF_A8:
				a = in[0];
				break;
			case Ogre::PF_L8:
				r = g = b = in[0];
				break;
			case Ogre::PF_BYTE_LA:
				r = g = b = in[0];
				a = in[1];
				break;
			case Ogre::PF_A8R8G8B8:
			case Ogre::PF_X8R8G8B8: {
				Ogre::uint32 value;
				std::memcpy(&value, in, 4);
				r = static_cast<Ogre::uint8>(value >> 16);
				g = static_cast<Ogre::uint8>(value >> 8);
				b = static_cast<Ogre::uint8>(value);
				if (source.format == Ogre::PF_A8R8G8B8) {
					a = static_cast<Ogre::uint8>(value >> 24);
				}
				break;
			}
			default:
				break;
			}
			destination[0] = std::byte(r);
			destination[1] = std::byte(g);
			destination[2] = std::byte(b);
			destination[3] = std::byte(a);
		}
	}
}

uint64_t average(uint64_t sum, uint64_t area)
{
	const uint64_t value = (2 * sum + area - 1) / (2 * area);
	const bool tie = 2 * sum == (2 * value + 1) * area;
	return tie && value % 16 == 15 && value < 112 ? value + 1 : value;
}

void halve(const std::byte* source, size_t width, size_t height, std::byte* destination)
{
	const size_t outWidth = std::max<size_t>(1, width / 2);
	const size_t outHeight = std::max<size_t>(1, height / 2);
	const uint64_t area = uint64_t(width) * height;
	for (size_t y = 0; y < outHeight; y++) {
		const size_t top = y * height;
		const size_t bottom = top + height;
		for (size_t x = 0; x < outWidth; x++) {
			const size_t left = x * width;
			const size_t right = left + width;
			uint64_t sum[4] = {};
			for (size_t sourceY = top / outHeight; sourceY * outHeight < bottom; sourceY++) {
				const uint64_t weightY =
					std::min(bottom, (sourceY + 1) * outHeight) - std::max(top, sourceY * outHeight);
				for (size_t sourceX = left / outWidth; sourceX * outWidth < right; sourceX++) {
					const uint64_t weight =
						weightY * (std::min(right, (sourceX + 1) * outWidth) - std::max(left, sourceX * outWidth));
					for (size_t channel = 0; channel < 4; channel++) {
						sum[channel] +=
							weight * std::to_integer<unsigned>(source[(sourceY * width + sourceX) * 4 + channel]);
					}
				}
			}
			for (size_t channel = 0; channel < 4; channel++) {
				destination[(y * outWidth + x) * 4 + channel] = std::byte(average(sum[channel], area));
			}
		}
	}
}

} // namespace

OgreTexture::OgreTexture(
	OgreRenderSystem& renderSystem,
	Ogre::ResourceManager* creator,
	const Ogre::String& name,
	Ogre::ResourceHandle handle,
	const Ogre::String& group,
	bool isManual,
	Ogre::ManualResourceLoader* loader
)
	: Texture(creator, name, handle, group, isManual, loader), renderSystem(renderSystem)
{
}

OgreTexture::~OgreTexture()
{
	if (isLoaded()) {
		unload();
	}
	else {
		freeInternalResources();
	}
}

Ogre::PixelFormat OgreTexture::nativeFormat(Ogre::PixelFormat format)
{
	switch (format) {
	case Ogre::PF_A8:
	case Ogre::PF_L8:
	case Ogre::PF_BYTE_LA:
	case Ogre::PF_A8R8G8B8:
	case Ogre::PF_X8R8G8B8:
		return format;
	default:
		return Ogre::PixelUtil::hasAlpha(format) ? Ogre::PF_A8R8G8B8 : Ogre::PF_X8R8G8B8;
	}
}

void OgreTexture::loadImpl()
{
	if (mUsage & Ogre::TU_RENDERTARGET) {
		createInternalResources();
		return;
	}

	if (getTextureType() != Ogre::TEX_TYPE_1D && getTextureType() != Ogre::TEX_TYPE_2D) {
		OGRE_EXCEPT(
			Ogre::Exception::ERR_NOT_IMPLEMENTED, "Only 1D and 2D textures are supported", "OgreTexture::loadImpl"
		);
	}

	Ogre::Image img;
	Ogre::DataStreamPtr dstream = Ogre::ResourceGroupManager::getSingleton().openResource(mName, mGroup, true, this);

	const size_t pos = mName.find_last_of(".");
	const Ogre::String ext = mName.substr(pos + 1);

	img.load(dstream, ext);
	Ogre::ConstImagePtrList imagePtrs;
	imagePtrs.push_back(&img);
	_loadImages(imagePtrs);
}

void OgreTexture::createInternalResourcesImpl()
{
	if (mSrcWidth == 0 || mSrcHeight == 0) {
		mSrcWidth = mWidth;
		mSrcHeight = mHeight;
	}

	if (mUsage & Ogre::TU_RENDERTARGET) {
		OGRE_EXCEPT(
			Ogre::Exception::ERR_NOT_IMPLEMENTED,
			"Render target textures are not supported",
			"OgreTexture::createInternalResourcesImpl"
		);
	}
	if (getTextureType() != Ogre::TEX_TYPE_1D && getTextureType() != Ogre::TEX_TYPE_2D) {
		freeInternalResources();
		OGRE_EXCEPT(
			Ogre::Exception::ERR_NOT_IMPLEMENTED,
			"Only 1D and 2D textures are supported",
			"OgreTexture::createInternalResourcesImpl"
		);
	}

	const Ogre::PixelFormat format = mFormat == Ogre::PF_UNKNOWN ? Ogre::PF_X8R8G8B8 : nativeFormat(mFormat);
	const size_t limit = renderSystem.getDevice().maxTextureSize();
	const size_t width = std::min(mSrcWidth, limit);
	const size_t height = std::min(mSrcHeight, limit);
	const size_t chain = std::bit_width(std::max(width, height));

	mMipmapsHardwareGenerated = (mUsage & Ogre::TU_AUTOMIPMAP) && mNumRequestedMipmaps != 0;
	levels = mMipmapsHardwareGenerated || mNumRequestedMipmaps == Ogre::MIP_UNLIMITED
				 ? chain
				 : std::min(mNumRequestedMipmaps + 1, chain);

	mWidth = width;
	mHeight = height;
	mDepth = 1;
	mFormat = format;
	mSize = calculateSize();

	if (mWidth != mSrcWidth || mHeight != mSrcHeight) {
		Ogre::LogManager::getSingleton().logMessage("Gpu : ***** Dimensions altered by the render system");
		Ogre::LogManager::getSingleton().logMessage(
			"Gpu : ***** Source image dimensions : " + Ogre::StringConverter::toString(mSrcWidth) + "x" +
			Ogre::StringConverter::toString(mSrcHeight)
		);
		Ogre::LogManager::getSingleton().logMessage(
			"Gpu : ***** Texture dimensions : " + Ogre::StringConverter::toString(mWidth) + "x" +
			Ogre::StringConverter::toString(mHeight)
		);
	}

	const size_t exposed = mMipmapsHardwareGenerated ? 1 : levels;
	mNumMipmaps = exposed - 1;
	const Ogre::HardwareBuffer::Usage usage =
		(mUsage & Ogre::TU_DYNAMIC) ? Ogre::HardwareBuffer::HBU_DYNAMIC : Ogre::HardwareBuffer::HBU_STATIC;

	surfaces.clear();
	for (size_t mip = 0; mip < exposed; mip++) {
		surfaces.push_back(
			Ogre::HardwarePixelBufferSharedPtr(new OgreHardwarePixelBuffer(
				*this, std::max<size_t>(1, mWidth >> mip), std::max<size_t>(1, mHeight >> mip), mFormat, usage
			))
		);
	}
	modified = true;
}

void OgreTexture::freeInternalResourcesImpl()
{
	surfaces.clear();
	if (texture) {
		renderSystem._destroy(texture);
		texture = {};
	}
}

Ogre::HardwarePixelBufferSharedPtr OgreTexture::getBuffer(size_t face, size_t mipmap)
{
	if (face >= getNumFaces()) {
		OGRE_EXCEPT(
			Ogre::Exception::ERR_INVALIDPARAMS, "A three dimensional cube has six faces", "OgreTexture::getBuffer"
		);
	}
	if (mipmap > mNumMipmaps) {
		OGRE_EXCEPT(Ogre::Exception::ERR_INVALIDPARAMS, "Mipmap index out of range", "OgreTexture::getBuffer");
	}
	return surfaces[mipmap];
}

Gpu::Texture OgreTexture::getGpuTexture()
{
	if (surfaces.empty()) {
		return {};
	}
	if (texture && !modified) {
		return texture;
	}

	size_t total = 0;
	for (size_t level = 0; level < levels; level++) {
		total += std::max<size_t>(1, mWidth >> level) * std::max<size_t>(1, mHeight >> level) * 4;
	}

	std::vector<std::byte> pixels(total);
	std::byte* previous = nullptr;
	std::byte* out = pixels.data();
	for (size_t level = 0; level < levels; level++) {
		const size_t width = std::max<size_t>(1, mWidth >> level);
		const size_t height = std::max<size_t>(1, mHeight >> level);
		if (level == 0 || !mMipmapsHardwareGenerated) {
			expand(static_cast<OgreHardwarePixelBuffer*>(surfaces[level].get())->getPixels(), out);
		}
		else {
			halve(
				previous, std::max<size_t>(1, mWidth >> (level - 1)), std::max<size_t>(1, mHeight >> (level - 1)), out
			);
		}
		previous = out;
		out += width * height * 4;
	}

	if (texture) {
		renderSystem._destroy(texture);
	}
	Gpu::TextureDesc textureDesc;
	textureDesc.width = static_cast<uint32_t>(mWidth);
	textureDesc.height = static_cast<uint32_t>(mHeight);
	textureDesc.levels = static_cast<uint32_t>(levels);
	texture = renderSystem.getDevice().createTexture(textureDesc, pixels);
	modified = false;
	return texture;
}

} // namespace RBX::Render
