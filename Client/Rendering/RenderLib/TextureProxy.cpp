#include "renderlib/TextureProxy.h"

#include "renderlib/G3DRenderDevice.h"
#include "util/standardout.h"

#include <G3D/GImage.h>
#include <algorithm>

namespace RBX::Render {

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

std::shared_ptr<G3DTexture> TextureProxy::getIfResolved() const
{
	return texture;
}

const std::shared_ptr<G3DTexture>& TextureProxy::resolve(G3DRenderDevice* rd)
{
	if (!loaded) {
		if (!shadeTexture.isNull()) {
			char encodedFileName[1024];

			sprintf(
				encodedFileName, "%g%g%g%s", shadeColor.r, shadeColor.g, shadeColor.b, shadeTexture->filename.c_str()
			);

			texture = textureManager->findTexture(encodedFileName);

			if (!texture) {
				static std::string lastFilename = shadeTexture->filename;
				static G3D::GImage cachedBumpImage(lastFilename, G3D::GImage::AUTODETECT);

				if (lastFilename != shadeTexture->filename) {
					lastFilename = shadeTexture->filename;
					cachedBumpImage.load(lastFilename, G3D::GImage::AUTODETECT);
				}

				G3D::GImage bumpImage(cachedBumpImage);
				G3D::Color3uint8 colorTable[256];

				for (int i = 0; i < 256; i++) {
					colorTable[i].r = colorTable[i].g = colorTable[i].b = i;
					shadePixel(shadeColor, colorTable[i]);
				}

				int numPixels = bumpImage.width * bumpImage.height;

				for (int i = 0; i < numPixels; i++) {
					bumpImage.pixel3()[i] = colorTable[bumpImage.pixel3()[i].r];
				}

				texture = G3DTexture::fromGImage(rd->getDevice(), bumpImage, Gpu::Format::Rgb8, G3DTexture::Settings());

				textureManager->cacheTexture(texture, encodedFileName);
			}
		}
		else if (root.isNull()) {
			try {
				if (filename == "") {
					texture = G3DTexture::createEmpty(rd->getDevice(), 8, 8);
				}
				else {
					texture =
						textureManager->loadTexture(filename, tiled ? Gpu::Address::Repeat : Gpu::Address::Border);
				}
			}
			catch (std::exception& e) {
				StandardOut::singleton()->print(
					MESSAGE_ERROR, "Failed to load texture '%s', %s", filename.c_str(), e.what()
				);
				texture = nullptr;
			}
			catch (...) {
				StandardOut::singleton()->print(
					MESSAGE_ERROR, "Failed to load texture '%s', unknown exception", filename.c_str()
				);
				texture = nullptr;
			}
		}
		else {
			std::shared_ptr<G3DTexture> t = root->resolve(rd);

			if (t && !t->opaque()) {
				texture = t->alphaOnlyVersion();
			}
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

G3D::Vector2 TextureProxy::getSize()
{
	std::shared_ptr<G3DTexture> t = getIfResolved();
	G3D::Vector2 size;

	if (t) {
		size.x = (float) t->texelWidth();
		size.y = (float) t->texelHeight();
	}
	else {
		size.y = 0;
		size.x = 0;
	}

	return size;
}

} // namespace RBX::Render
