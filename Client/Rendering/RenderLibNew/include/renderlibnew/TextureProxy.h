#ifndef RENDERLIBNEW_TEXTUREPROXY_H
#define RENDERLIBNEW_TEXTUREPROXY_H

#include "rbxgraphics/TextureProxyBase.h"
#include "renderlib/G3DTexture.h"
#include "renderlib/G3DTextureManager.h"

#include <G3D/Color3.h>
#include <G3D/Color3uint8.h>
#include <OgreTexture.h>
#include <memory>

namespace RBX::Render {
class G3DRenderDevice;
} // namespace RBX::Render

namespace RBX::RenderNew {

class RenderScene;
class TextureProxy;

using TextureProxyRef = G3D::ReferenceCountedPointer<TextureProxy>;

class TextureProxy : public TextureProxyBase
{
protected:
	std::shared_ptr<Render::G3DTexture> texture;
	bool loaded;
	Render::G3DTextureManager* textureManager;
	bool tiled;
	TextureProxyRef root;
	TextureProxyRef shadeTexture;
	G3D::Color3 shadeColor;
	Ogre::TexturePtr m_texture;

	friend class RenderScene;

	TextureProxy(TextureProxyRef root) : loaded(false), textureManager(nullptr), root(root) { filename = ""; }

public:
	TextureProxy(const std::string& filename) : loaded(false) { this->filename = filename; }

	TextureProxy(Render::G3DTextureManager& textureManager, const std::string& filename, bool tiled)
		: loaded(false), textureManager(&textureManager), tiled(tiled)
	{
		this->filename = filename;
	}

	~TextureProxy() override;

	TextureProxyRef shade(const G3D::Color3& baseColor, const TextureProxyRef& baseTex);

	TextureProxyRef alphaOnlyVersion();

	virtual std::shared_ptr<Render::G3DTexture> getIfResolved() const;
	virtual const std::shared_ptr<Render::G3DTexture>& resolve(Render::G3DRenderDevice* rd);

	static void shadePixel(const G3D::Color3uint8& base, G3D::Color3uint8& lighting);

	G3D::Vector2 getSize() override;
};

} // namespace RBX::RenderNew

#endif // RENDERLIBNEW_TEXTUREPROXY_H
