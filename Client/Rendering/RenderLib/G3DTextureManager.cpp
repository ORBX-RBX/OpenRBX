#include "renderlib/G3DTextureManager.h"

#include <optional>

namespace RBX::Render {

G3DTextureManager::G3DTextureManager(Gpu::Device& device, size_t _sizeHint)
	: size(0), sizeHint(_sizeHint), device(device)
{
}

unsigned int G3DTextureManager::TextureArgs::hashCode() const
{
	return (int) wrap + ::hashCode(filename);
}

bool G3DTextureManager::TextureArgs::operator==(const TextureArgs& other) const
{
	return (wrap == other.wrap) && (filename == other.filename);
}

std::shared_ptr<G3DTexture> G3DTextureManager::findTexture(const std::string& filename, Gpu::Address wrap)
{
	TextureArgs args;

	args.filename = filename;
	args.wrap = wrap;

	std::shared_ptr<G3DTexture> texture;
	cache.get(args, texture);
	return texture;
}

bool G3DTextureManager::cacheTexture(
	std::shared_ptr<G3DTexture> texture, const std::string& filename, Gpu::Address wrap
)
{
	TextureArgs args;

	args.filename = filename;
	args.wrap = wrap;

	if (cache.containsKey(args)) {
		return false;
	}
	cache.set(args, texture);
	size += texture->sizeInMemory();
	checkCacheSize();
	return true;
}

std::shared_ptr<G3DTexture> G3DTextureManager::loadTexture(const std::string& filename, Gpu::Address wrap)
{
	TextureArgs args;

	args.filename = filename;
	args.wrap = wrap;

	if (!cache.containsKey(args)) {
		std::shared_ptr<G3DTexture> texture =
			G3DTexture::fromFile(device, filename, std::nullopt, G3DTexture::DIM_2D, {.wrapMode = wrap});

		cache.set(args, texture);
		size += texture->sizeInMemory();
		checkCacheSize();
	}
	return cache[args];
}

void G3DTextureManager::checkCacheSize()
{
	if (size <= sizeHint) {
		return;
	}

	G3D::Array<TextureArgs> staleEntry;
	getStaleEntries(staleEntry);

	staleEntry.randomize();

	while ((size > sizeHint) && (staleEntry.size() > 0)) {
		size -= cache[staleEntry.last()]->sizeInMemory();
		cache.remove(staleEntry.pop());
	}
}

void G3DTextureManager::getStaleEntries(G3D::Array<TextureArgs>& staleEntry)
{
	G3D::Table<TextureArgs, std::shared_ptr<G3DTexture>>::Iterator current = cache.begin();
	G3D::Table<TextureArgs, std::shared_ptr<G3DTexture>>::Iterator end = cache.end();

	while (current != end) {
		if (current->value.use_count() == 1) {
			staleEntry.append(current->key);
		}
		++current;
	}
}

} // namespace RBX::Render
