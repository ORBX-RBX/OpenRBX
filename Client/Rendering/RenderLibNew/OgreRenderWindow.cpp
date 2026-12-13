#include "renderlibnew/OgreRenderWindow.h"

#include "renderlibnew/OgreRenderSystem.h"

#include <OgreException.h>
#include <OgreImageCodec.h>
#include <OgreLogManager.h>
#include <OgreStringConverter.h>
#include <OgreViewport.h>
#include <algorithm>
#include <bit>
#include <sstream>
#include <vector>

namespace RBX::Render {

namespace {

constexpr unsigned int D3DMULTISAMPLE_NONMASKABLE = 1;
constexpr unsigned int D3DMULTISAMPLE_2_SAMPLES = 2;

} // namespace

OgreRenderWindow::OgreRenderWindow(OgreRenderSystem& renderSystem) : renderSystem(renderSystem)
{
	mIsFullScreen = false;
	mActive = false;
}

OgreRenderWindow::~OgreRenderWindow()
{
	destroy();
}

void OgreRenderWindow::create(
	const Ogre::String& name,
	unsigned int width,
	unsigned int height,
	bool fullScreen,
	const Ogre::NameValuePairList* miscParams
)
{
	unsigned int fsaaType = 0;
	unsigned int fsaaQuality = 0;
	unsigned int colourDepth = 32;
	Gpu::Swapchain externalHandle = {};

	if (miscParams) {
		Ogre::NameValuePairList::const_iterator opt;
		opt = miscParams->find("swapchain");
		if (opt != miscParams->end()) {
			externalHandle = {Ogre::StringConverter::parseUnsignedInt(opt->second)};
		}
		opt = miscParams->find("colourDepth");
		if (opt != miscParams->end()) {
			colourDepth = Ogre::StringConverter::parseUnsignedInt(opt->second);
		}
		opt = miscParams->find("FSAA");
		if (opt != miscParams->end()) {
			fsaaType = Ogre::StringConverter::parseUnsignedInt(opt->second);
		}
		opt = miscParams->find("FSAAQuality");
		if (opt != miscParams->end()) {
			fsaaQuality = Ogre::StringConverter::parseUnsignedInt(opt->second);
		}
	}

	if (target) {
		destroy();
	}
	swapchain = externalHandle;

	const uint32_t counts = renderSystem.getDevice().sampleCounts();
	samples = 1;
	if (fsaaType == D3DMULTISAMPLE_NONMASKABLE) {
		uint32_t level = fsaaQuality;
		for (uint32_t count = 2; count <= counts; count <<= 1) {
			if (counts & count) {
				samples = count;
				if (level-- == 0) {
					break;
				}
			}
		}
	}
	else if (fsaaType >= D3DMULTISAMPLE_2_SAMPLES) {
		samples = std::bit_floor(counts & ((std::bit_floor(fsaaType) << 1) - 1));
	}

	mName = name;
	mWidth = requestedWidth = width;
	mHeight = requestedHeight = height;
	mColourDepth = colourDepth;
	mIsFullScreen = fullScreen;
	mLeft = 0;
	mTop = 0;

	std::ostringstream str;
	str << "Gpu : Created Gpu Rendering Window '" << mName << "' : " << mWidth << "x" << mHeight << ", " << mColourDepth
		<< "bpp";
	Ogre::LogManager::getSingleton().logMessage(Ogre::LML_NORMAL, str.str());

	createTarget();

	mActive = true;
	closed = false;
}

void OgreRenderWindow::createTarget()
{
	Gpu::TargetDesc targetDesc;
	targetDesc.width = std::max(1u, mWidth);
	targetDesc.height = std::max(1u, mHeight);
	targetDesc.samples = samples;
	target = renderSystem.getDevice().createTarget(targetDesc);
}

void OgreRenderWindow::destroy()
{
	if (target) {
		renderSystem._releaseTarget(target);
		target = {};
	}
	swapchain = {};
	mActive = false;
	closed = true;
}

void OgreRenderWindow::reposition(int left, int top)
{
	if (!mIsFullScreen) {
		mLeft = left;
		mTop = top;
	}
}

void OgreRenderWindow::resize(unsigned int width, unsigned int height)
{
	if (!mIsFullScreen) {
		requestedWidth = width;
		requestedHeight = height;
	}
}

void OgreRenderWindow::windowMovedOrResized()
{
	if (closed || (mWidth == requestedWidth && mHeight == requestedHeight)) {
		return;
	}

	renderSystem._releaseTarget(target);
	mWidth = requestedWidth;
	mHeight = requestedHeight;
	createTarget();

	ViewportList::iterator it = mViewportList.begin();
	while (it != mViewportList.end()) {
		(*it++).second->_updateDimensions();
	}
}

void OgreRenderWindow::swapBuffers(bool waitForVSync)
{
	if (swapchain && target) {
		renderSystem._present(swapchain, target);
	}
}

void OgreRenderWindow::writeContentsToFile(const Ogre::String& filename)
{
	const size_t width = std::max(1u, mWidth);
	const size_t height = std::max(1u, mHeight);
	std::vector<std::byte> pixels(width * height * 4);
	renderSystem._readTarget(target, pixels);

	std::vector<Ogre::uchar> rgb(width * height * 3);
	for (size_t i = 0; i < width * height; i++) {
		rgb[i * 3] = std::to_integer<Ogre::uchar>(pixels[i * 4]);
		rgb[i * 3 + 1] = std::to_integer<Ogre::uchar>(pixels[i * 4 + 1]);
		rgb[i * 3 + 2] = std::to_integer<Ogre::uchar>(pixels[i * 4 + 2]);
	}

	Ogre::ImageCodec::ImageData* imgData = new Ogre::ImageCodec::ImageData();
	Ogre::Codec::CodecDataPtr ptr(imgData);
	imgData->width = width;
	imgData->height = height;
	imgData->depth = 1;
	imgData->format = Ogre::PF_BYTE_RGB;
	imgData->size = rgb.size();

	Ogre::MemoryDataStreamPtr stream(new Ogre::MemoryDataStream(rgb.data(), rgb.size(), false));

	size_t pos = filename.find_last_of(".");
	Ogre::String extension;
	if (pos == Ogre::String::npos) {
		OGRE_EXCEPT(
			Ogre::Exception::ERR_INVALIDPARAMS,
			"Unable to determine image type for '" + filename + "' - invalid extension.",
			"OgreRenderWindow::writeContentsToFile"
		);
	}
	while (pos != filename.length() - 1) {
		extension += filename[++pos];
	}

	Ogre::Codec* pCodec = Ogre::Codec::getCodec(extension);
	pCodec->codeToFile(stream, filename, ptr);
}

} // namespace RBX::Render
