#ifndef RENDERLIB_MATERIAL_H
#define RENDERLIB_MATERIAL_H

#include "renderlib/TextureProxy.h"

#include <G3D/Array.h>
#include <G3D/Color3.h>
#include <G3D/ReferenceCount.h>
#include <memory>

namespace RBX::Render {

class Material : public G3D::ReferenceCountedObject
{
public:
	class Level
	{
	private:
		bool emptyLevel;
		TextureProxyRef mMatte;
		TextureProxyRef mBaseTexture;
		G3D::Color3 mColor;
		float mSpecular;
		float mShiny;
		float mReflect;
		float mTransparent;

		Level(
			TextureProxyRef baseTexture,
			G3D::Color3 color,
			float specular,
			float shiny,
			float reflect,
			float transparent
		);

		bool isEmptyLevel() const { return emptyLevel; }

	public:
		Level();
		~Level();

		std::shared_ptr<G3DTexture> baseTexture(G3DRenderDevice* rd) const
		{
			if (mBaseTexture.isNull()) {
				return nullptr;
			}

			return mBaseTexture->resolve(rd);
		}

		void setBaseTexture(TextureProxyRef baseTexture);
		std::shared_ptr<G3DTexture> matte(G3DRenderDevice* rd) const
		{
			if (mMatte.isNull()) {
				return nullptr;
			}

			return mMatte->resolve(rd);
		}

		const G3D::Color3& color() const { return mColor; }

		float specular() const { return mSpecular; }

		float shiny() const { return mShiny; }

		float reflect() const { return mReflect; }

		float transparent() const { return mTransparent; }

		void configureRenderDevice(G3DRenderDevice* renderDevice) const;

		friend class Material;
	};

private:
	G3D::Array<Level> levels;

public:
	Material();
	~Material() override;

	const Level& appendEmptyLevel();
	const Level& appendLevel(G3D::Color3 color, float specular, float shiny, float reflect, float transparent);
	const Level& appendLevel(
		TextureProxyRef baseTexture, G3D::Color3 color, float specular, float shiny, float reflect, float transparent
	);

	unsigned int levelCount() const;
	Level& getLevel(int index);
	const Level* detailLevel(float lvl) const
	{
		if (levels.size() == 0) {
			return nullptr;
		}

		const Level* level = &levels[G3D::iClamp((int) (levels.size() * lvl), 0, levels.size() - 1)];

		return level->isEmptyLevel() ? nullptr : level;
	}
	bool veryTransparent() const;
};

} // namespace RBX::Render

#endif // RENDERLIB_MATERIAL_H
