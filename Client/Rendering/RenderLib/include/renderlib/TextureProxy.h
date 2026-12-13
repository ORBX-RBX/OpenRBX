#ifndef RENDERLIB_TEXTUREPROXY_H
#define RENDERLIB_TEXTUREPROXY_H

#include "rbxgraphics/TextureProxyBase.h"
#include "renderlib/G3DTexture.h"
#include "renderlib/G3DTextureManager.h"

#include <G3D/Color3.h>
#include <G3D/Color3uint8.h>
#include <memory>

namespace RBX::Render {

class G3DRenderDevice;

class TextureProxy;

using TextureProxyRef = G3D::ReferenceCountedPointer<TextureProxy>;

class TextureProxy : public TextureProxyBase
{
protected:
	std::shared_ptr<G3DTexture> texture;
	bool loaded;
	G3DTextureManager* textureManager;
	bool tiled;
	TextureProxyRef root;
	TextureProxyRef shadeTexture;
	G3D::Color3 shadeColor;

	TextureProxy(TextureProxyRef root) : loaded(false), textureManager(nullptr), root(root) { filename = ""; }

public:
	TextureProxy(G3DTextureManager& textureManager, const std::string& filename, bool tiled)
		: loaded(false), textureManager(&textureManager), tiled(tiled)
	{
		this->filename = filename;
	}

	TextureProxyRef shade(const G3D::Color3& baseColor, const TextureProxyRef& baseTex);

	TextureProxyRef alphaOnlyVersion();

	virtual std::shared_ptr<G3DTexture> getIfResolved() const;
	virtual const std::shared_ptr<G3DTexture>& resolve(G3DRenderDevice* rd);

	static void shadePixel(const G3D::Color3uint8& base, G3D::Color3uint8& lighting);

	G3D::Vector2 getSize() override;
};

} // namespace RBX::Render

#endif // RENDERLIB_TEXTUREPROXY_H
