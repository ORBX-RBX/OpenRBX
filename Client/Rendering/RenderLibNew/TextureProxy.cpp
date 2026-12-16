#include "renderlibnew/TextureProxy.h"

#include "appdraw/VisualEngine.h"
#include "util/standardout.h"

#include <G3D/GImage.h>
#include <G3D/format.h>
#include <OgreDataStream.h>
#include <OgreImage.h>
#include <OgreLogManager.h>
#include <OgreResourceGroupManager.h>
#include <OgreStringConverter.h>
#include <OgreTextureManager.h>
#include <algorithm>
#include <cstring>
#include <fstream>
#include <unordered_map>

namespace RBX::RenderNew {

void TextureProxy::shadePixel(const G3D::Color3uint8& base, G3D::Color3uint8& lighting)
{
	for (int i = 0; i < 3; i++) {
		const int shade = lighting[i];
		float color = base[i];

		if (shade > 130) {
			float a = std::min(float((shade - 128.0) / 128.0), 1.0f);
			color = (1.0 - a) * color + 255.0 * a;
		}
		else if (shade < 126) {
			float a = shade / 128.0;
			a = 0.5 + a * 0.5;
			color = color * a;
		}

		lighting[i] = std::min(255, std::max(0, G3D::iRound(255.0 * pow(color / 255.0, 1.0))));
	}
}

TextureProxyRef TextureProxy::shade(const G3D::Color3& baseColor, const TextureProxyRef& baseTex)
{
	TextureProxy* answer = new TextureProxy(baseTex);

	answer->textureManager = textureManager;
	answer->root = baseTex;
	answer->shadeColor = baseColor;
	answer->shadeTexture = this;

	return answer;
}

std::shared_ptr<Render::G3DTexture> TextureProxy::getIfResolved() const
{
	return texture;
}

static int nearestPower(int value)
{
	if (value < 2) {
		return 2;
	}

	int result = 1;
	while (result < value) {
		result += result;
	}
	return result;
}

static void halve1DImage(
	int components,
	unsigned int width,
	unsigned int height,
	const unsigned char* in,
	unsigned char* out,
	int elementSize,
	int rowSize,
	int groupSize
)
{
	int halfWidth = width / 2;
	int halfHeight = height / 2;
	const unsigned char* src = in;
	unsigned char* dest = out;

	if (height == 1) {
		for (int jj = 0; jj < halfWidth; jj++) {
			for (int kk = 0; kk < components; kk++) {
				*dest = (src[0] + src[groupSize]) / 2;
				src += elementSize;
				dest++;
			}
			src += groupSize;
		}
	}
	else if (width == 1) {
		int padBytes = rowSize - width * groupSize;
		for (int jj = 0; jj < halfHeight; jj++) {
			for (int kk = 0; kk < components; kk++) {
				*dest = (src[0] + src[rowSize]) / 2;
				src += elementSize;
				dest++;
			}
			src += padBytes;
			src += rowSize;
		}
	}
}

static void halveImage(
	unsigned int width,
	unsigned int height,
	int components,
	const unsigned char* in,
	unsigned char* out,
	int elementSize,
	int rowSize,
	int groupSize
)
{
	if (width == 1 || height == 1) {
		halve1DImage(components, width, height, in, out, elementSize, rowSize, groupSize);
		return;
	}

	int newWidth = width / 2;
	int newHeight = height / 2;
	int padBytes = rowSize - width * groupSize;
	unsigned char* s = out;
	const unsigned char* t = in;

	for (int i = 0; i < newHeight; i++) {
		for (int j = 0; j < newWidth; j++) {
			for (int k = 0; k < components; k++) {
				s[0] = (t[0] + t[groupSize] + t[rowSize] + t[rowSize + groupSize] + 2) / 4;
				s++;
				t += elementSize;
			}
			t += groupSize;
		}
		t += padBytes;
		t += rowSize;
	}
}

static bool shadeResourceGroupReady = false;
static std::string shadeResourceGroup = "shadetex";

G3D::Vector2 TextureProxy::getSize()
{
	G3D::Vector2 size;

	if (!m_texture.isNull()) {
		size.x = (float) m_texture->getWidth();
		size.y = (float) m_texture->getHeight();
	}
	else {
		size.y = 0;
		size.x = 0;
	}

	return size;
}

TextureProxy::~TextureProxy()
{
	if (!m_texture.isNull() && m_texture->getName() == shadeResourceGroup) {
		m_texture.setNull();
		Ogre::ResourceGroupManager::getSingleton().unloadUnreferencedResourcesInGroup(shadeResourceGroup, true);
		Ogre::StringVectorPtr names =
			Ogre::ResourceGroupManager::getSingleton().listResourceNames(shadeResourceGroup, false);
		Ogre::LogManager::getSingleton().logMessage(
			"RBX shadetex remaining: " + Ogre::StringConverter::toString(names->size())
		);
	}
}

const std::shared_ptr<Render::G3DTexture>& TextureProxy::resolve(Render::G3DRenderDevice* rd)
{
	Ogre::VisualEngine* engine = reinterpret_cast<Ogre::VisualEngine*>(rd);

	if (!loaded) {
		if (!shadeTexture.isNull()) {
			if (!shadeResourceGroupReady) {
				Ogre::ResourceGroupManager::getSingleton().createResourceGroup(shadeResourceGroup);
				Ogre::ResourceGroupManager::getSingleton().initialiseResourceGroup(shadeResourceGroup);
				shadeResourceGroupReady = true;
			}

			if (!m_texture.isNull()) {
				Ogre::LogManager::getSingleton().logMessage("RBX Texture " + m_texture->getName() + " overwritten");
			}

			char encodedFileName[1024];
			sprintf(
				encodedFileName, "%g%g%g%s", shadeColor.r, shadeColor.g, shadeColor.b, shadeTexture->filename.c_str()
			);

			m_texture = Ogre::TextureManager::getSingleton().getByName(std::string(encodedFileName));
			if (!m_texture.isNull()) {
				root = nullptr;
				shadeTexture = nullptr;
				loaded = true;
				return texture;
			}

			struct CachedBumpData
			{
				size_t width = 0;
				size_t height = 0;
				std::vector<unsigned char> rgb;
			};
			static std::unordered_map<std::string, CachedBumpData> bumpCache;
			auto bumpIt = bumpCache.find(shadeTexture->filename);
			if (bumpIt == bumpCache.end()) {
				Ogre::Image diskBump;
				diskBump.load(shadeTexture->filename, "General");
				CachedBumpData entry;
				entry.width = diskBump.getWidth();
				entry.height = diskBump.getHeight();
				const size_t bytes = entry.width * entry.height * 3;
				entry.rgb.assign(diskBump.getData(), diskBump.getData() + bytes);
				bumpIt = bumpCache.emplace(shadeTexture->filename, std::move(entry)).first;
			}
			const CachedBumpData& bumpSrc = bumpIt->second;
			std::vector<unsigned char> shadedBuf = bumpSrc.rgb;

			G3D::Color3uint8 colorTable[256];
			for (int i = 0; i < 256; i++) {
				colorTable[i].r = colorTable[i].g = colorTable[i].b = i;
				shadePixel(G3D::Color3uint8(shadeColor), colorTable[i]);
			}

			int numPixels = static_cast<int>(bumpSrc.height * bumpSrc.width);
			for (int i = 0; i < numPixels; i++) {
				unsigned char* pixel = shadedBuf.data() + i * 3;
				const G3D::Color3uint8& shaded = colorTable[pixel[0]];
				pixel[0] = shaded.r;
				pixel[1] = shaded.g;
				pixel[2] = shaded.b;
			}

			Ogre::Image shadedImage;
			std::vector<unsigned char> mipData;
			if (!engine->m_textureSquareOnly) {
				int width = static_cast<int>(bumpSrc.width);
				int height = static_cast<int>(bumpSrc.height);

				unsigned int size = (width > height ? width : height) - 1;
				size |= size >> 16;
				size |= size >> 8;
				size |= size >> 4;
				size |= size >> 2;
				size |= size >> 1;
				size++;

				int numMipmaps = 0;
				if (size != 0) {
					while (!(size & 1)) {
						size >>= 1;
						numMipmaps++;
					}
				}

				mipData.resize(Ogre::Image::calculateSize(numMipmaps, 1, width, height, 1, Ogre::PF_BYTE_RGB), 0);

				unsigned char* dst = &mipData[0];
				unsigned char* prev = nullptr;
				int prevWidth = -1;
				int prevHeight = -1;
				for (int level = 0; level <= numMipmaps; level++) {
					if (level == 0) {
						memcpy(&mipData[0], shadedBuf.data(), width * height * 3);
					}
					else {
						halveImage(prevWidth, prevHeight, 3, prev, dst, 1, prevWidth * 3, 3);
					}

					prev = dst;
					dst += width * height * 3;
					prevWidth = width;
					prevHeight = height;

					if (width > 1) {
						width /= 2;
					}
					if (height > 1) {
						height /= 2;
					}
				}

				shadedImage.loadDynamicImage(
					&mipData[0], bumpSrc.width, bumpSrc.height, 1, Ogre::PF_BYTE_RGB, false, 1, numMipmaps
				);
			}
			else {
				shadedImage.loadDynamicImage(
					shadedBuf.data(), bumpSrc.width, bumpSrc.height, 1, Ogre::PF_BYTE_RGB, false, 1, 0
				);
			}

			std::string name(encodedFileName);
			m_texture = Ogre::TextureManager::getSingleton().create(name, shadeResourceGroup);
			m_texture->loadImage(shadedImage);

			root = nullptr;
			loaded = true;
		}
		else if (root.isNull()) {
			if (filename == "") {
				Ogre::LogManager::getSingleton().logMessage("filename is empty in resolve()\n");
			}
			else {
				Ogre::Image image;
				try {
					m_texture = Ogre::TextureManager::getSingleton().getByName(filename);
					if (m_texture.isNull()) {
						const char* extensions[] = {
							"png", "jpg", "bmp", "gif", "tif", "tiff", "pbm", "pgm", "tga", "dds", "xpm", "jig", "ico"
						};
						int count = 13;

						bool found = false;
						for (int i = 0; i < 13; i++) {
							size_t length = strlen(extensions[i]);
							std::string extension = std::string(".") + extensions[i];
							found = filename.size() > length &&
									filename.substr(filename.size() - length - 1).find(extension) != std::string::npos;
							if (found) {
								break;
							}
						}

						if (found) {
							image.load(filename, "General");
						}
						else {
							// Peek magic bytes to avoid exception-throwing format probing on extensionless cache files
							const char* detectedExt = nullptr;
							{
								std::ifstream hdr(filename.c_str(), std::ios_base::in | std::ios_base::binary);
								unsigned char magic[8] = {};
								if (hdr.read(reinterpret_cast<char*>(magic), 8) || hdr.gcount() >= 4) {
									if (magic[0] == 0x89 && magic[1] == 'P' && magic[2] == 'N' && magic[3] == 'G') {
										detectedExt = "png";
									}
									else if (magic[0] == 0xFF && magic[1] == 0xD8 && magic[2] == 0xFF) {
										detectedExt = "jpg";
									}
									else if (magic[0] == 'G' && magic[1] == 'I' && magic[2] == 'F' && magic[3] == '8') {
										detectedExt = "gif";
									}
									else if (magic[0] == 'B' && magic[1] == 'M') {
										detectedExt = "bmp";
									}
									else if (magic[0] == 'D' && magic[1] == 'D' && magic[2] == 'S' && magic[3] == ' ') {
										detectedExt = "dds";
									}
								}
							}
							if (detectedExt) {
								try {
									std::ifstream stream;
									stream.open(filename.c_str(), std::ios_base::in | std::ios_base::binary);
									Ogre::DataStreamPtr dataStream(new Ogre::FileStreamDataStream(&stream, false));
									image.load(dataStream, detectedExt);
									found = true;
								}
								catch (...) {
								}
							}
							for (int i = 0; !found && i < count; i++) {
								try {
									std::ifstream stream;
									stream.open(filename.c_str(), std::ios_base::in | std::ios_base::binary);
									Ogre::DataStreamPtr dataStream(new Ogre::FileStreamDataStream(&stream, false));
									image.load(dataStream, extensions[i]);
									found = true;
									break;
								}
								catch (...) {
									if (i == count - 1) {
										StandardOut::singleton()->print(
											MESSAGE_ERROR, "Failed to load texture '%s'", filename.c_str()
										);
										m_texture.setNull();
									}
								}
							}
						}

						if (found && image.getFormat() != Ogre::PF_UNKNOWN && image.getWidth() > 0 &&
							image.getHeight() > 0) {
							if (engine->m_antialiasing == 1) {
								int width = nearestPower(image.getWidth());
								int height = nearestPower(image.getHeight());

								if (width != image.getWidth() || height != image.getHeight()) {
									Ogre::LogManager::getSingleton().logMessage(
										"Texture resized: (" + Ogre::StringConverter::toString(image.getWidth()) + "," +
										Ogre::StringConverter::toString(image.getHeight()) + ") -> (" +
										Ogre::StringConverter::toString(width) + "," +
										Ogre::StringConverter::toString(height) + ")"
									);
									image.resize(width, height, Ogre::Image::FILTER_BILINEAR);
								}
							}

							m_texture = Ogre::TextureManager::getSingleton().create(filename, "General");
							m_texture->loadImage(image);
							Ogre::LogManager::getSingleton().logMessage("create tex=" + m_texture->getName());
						}
					}
				}
				catch (std::exception& e) {
					m_texture.setNull();
					Ogre::LogManager::getSingleton().logMessage(
						"RBX failed to load " + filename + " what(): " + e.what()
					);
				}
			}
		}
		else {
			std::shared_ptr<Render::G3DTexture> t = root->resolve(rd);

			if (t && !t->opaque()) {
				texture = t->alphaOnlyVersion();
			}
		}

		if (m_texture.isNull()) {
			Ogre::LogManager::getSingleton().logMessage("RBX texture not loaded in resolve()\n");
		}

		root = nullptr;
		shadeTexture = nullptr;
		loaded = true;
	}

	return texture;
}

TextureProxyRef TextureProxy::alphaOnlyVersion()
{
	return new TextureProxy(this);
}

} // namespace RBX::RenderNew
