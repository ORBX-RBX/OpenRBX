#ifndef RENDERLIB_G3DTEXTUREMANAGER_H
#define RENDERLIB_G3DTEXTUREMANAGER_H

#include "gpu/Device.h"
#include "renderlib/G3DTexture.h"

#include <G3D/Array.h>
#include <G3D/Table.h>
#include <cstddef>
#include <memory>
#include <string>

namespace RBX::Render {

class G3DTextureManager
{
private:
	class TextureArgs : public G3D::Hashable
	{
	public:
		std::string filename;
		Gpu::Address wrap;

		unsigned int hashCode() const override;

		bool operator==(const TextureArgs&) const;
	};

	G3D::Table<TextureArgs, std::shared_ptr<G3DTexture>> cache;

	size_t size;
	size_t sizeHint;
	Gpu::Device& device;

	void checkCacheSize();

	void getStaleEntries(G3D::Array<TextureArgs>& staleEntry);

public:
	G3DTextureManager(Gpu::Device& device, size_t _sizeHint = 10 * 1024 * 1024);

	Gpu::Device& getDevice() const { return device; }

	std::shared_ptr<G3DTexture> loadTexture(const std::string& filename, Gpu::Address wrap = Gpu::Address::Repeat);

	bool cacheTexture(
		std::shared_ptr<G3DTexture> texture, const std::string& filename, Gpu::Address wrap = Gpu::Address::Repeat
	);

	std::shared_ptr<G3DTexture> findTexture(const std::string& filename, Gpu::Address wrap = Gpu::Address::Repeat);
};

} // namespace RBX::Render

#endif // RENDERLIB_G3DTEXTUREMANAGER_H
