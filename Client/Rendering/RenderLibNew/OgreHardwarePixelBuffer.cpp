#include "renderlibnew/OgreHardwarePixelBuffer.h"

#include "renderlibnew/OgreTexture.h"

#include <OgreException.h>

namespace RBX::Render {

OgreHardwarePixelBuffer::OgreHardwarePixelBuffer(
	OgreTexture& texture, size_t width, size_t height, Ogre::PixelFormat format, Ogre::HardwareBuffer::Usage usage
)
	: HardwarePixelBuffer(width, height, 1, format, usage, false, false), texture(texture), bytes(mSizeInBytes),
	  pixels(width, height, 1, format, bytes.data())
{
}

Ogre::PixelBox OgreHardwarePixelBuffer::lockImpl(const Ogre::Image::Box lockBox, LockOptions options)
{
	if (options != HBL_READ_ONLY) {
		texture._notifyModified();
	}
	return pixels.getSubVolume(lockBox);
}

void OgreHardwarePixelBuffer::unlockImpl()
{
}

void OgreHardwarePixelBuffer::blitFromMemory(const Ogre::PixelBox& src, const Ogre::Image::Box& dstBox)
{
	if (!pixels.contains(dstBox)) {
		OGRE_EXCEPT(
			Ogre::Exception::ERR_INVALIDPARAMS,
			"destination box out of range",
			"OgreHardwarePixelBuffer::blitFromMemory"
		);
	}

	Ogre::PixelBox destination = pixels.getSubVolume(dstBox);
	if (src.getWidth() != dstBox.getWidth() || src.getHeight() != dstBox.getHeight() ||
		src.getDepth() != dstBox.getDepth()) {
		Ogre::Image::scale(src, destination, Ogre::Image::FILTER_BILINEAR);
	}
	else {
		Ogre::PixelUtil::bulkPixelConversion(src, destination);
	}
	texture._notifyModified();
}

void OgreHardwarePixelBuffer::blitToMemory(const Ogre::Image::Box& srcBox, const Ogre::PixelBox& dst)
{
	if (!pixels.contains(srcBox)) {
		OGRE_EXCEPT(
			Ogre::Exception::ERR_INVALIDPARAMS, "source box out of range", "OgreHardwarePixelBuffer::blitToMemory"
		);
	}

	const Ogre::PixelBox source = pixels.getSubVolume(srcBox);
	if (srcBox.getWidth() != dst.getWidth() || srcBox.getHeight() != dst.getHeight() ||
		srcBox.getDepth() != dst.getDepth()) {
		Ogre::Image::scale(source, dst, Ogre::Image::FILTER_BILINEAR);
	}
	else {
		Ogre::PixelUtil::bulkPixelConversion(source, dst);
	}
}

} // namespace RBX::Render
