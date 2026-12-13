#ifndef RENDERLIBNEW_OGREHARDWAREPIXELBUFFER_H
#define RENDERLIBNEW_OGREHARDWAREPIXELBUFFER_H

#include <OgreHardwarePixelBuffer.h>
#include <OgreImage.h>
#include <vector>

namespace RBX::Render {

class OgreTexture;

class OgreHardwarePixelBuffer : public Ogre::HardwarePixelBuffer
{
public:
	OgreHardwarePixelBuffer(
		OgreTexture& texture, size_t width, size_t height, Ogre::PixelFormat format, Ogre::HardwareBuffer::Usage usage
	);

	void blitFromMemory(const Ogre::PixelBox& src, const Ogre::Image::Box& dstBox) override;
	void blitToMemory(const Ogre::Image::Box& srcBox, const Ogre::PixelBox& dst) override;

	const Ogre::PixelBox& getPixels() const { return pixels; }

protected:
	Ogre::PixelBox lockImpl(const Ogre::Image::Box lockBox, LockOptions options) override;
	void unlockImpl() override;

private:
	OgreTexture& texture;
	std::vector<Ogre::uint8> bytes;
	Ogre::PixelBox pixels;
};

} // namespace RBX::Render

#endif // RENDERLIBNEW_OGREHARDWAREPIXELBUFFER_H
