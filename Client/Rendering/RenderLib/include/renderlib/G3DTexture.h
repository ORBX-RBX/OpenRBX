#ifndef RENDERLIB_G3DTEXTURE_H
#define RENDERLIB_G3DTEXTURE_H

#include "gpu/Device.h"

#include <G3D/GImage.h>
#include <G3D/Rect2D.h>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>

namespace RBX::Render {

class G3DTexture : public std::enable_shared_from_this<G3DTexture>
{
public:
	enum Dimension
	{
		DIM_2D = 2,
		DIM_CUBE_MAP = 5
	};

	enum InterpolateMode
	{
		TRILINEAR_MIPMAP = 3,
		BILINEAR_MIPMAP = 4,
		NEAREST_MIPMAP = 5,

		BILINEAR_NO_MIPMAP = 2,
		NEAREST_NO_MIPMAP = 6,
		NO_INTERPOLATION = 1
	};

	struct Settings
	{
		InterpolateMode interpolateMode = TRILINEAR_MIPMAP;
		Gpu::Address wrapMode = Gpu::Address::Repeat;
		float maxAnisotropy = 2.0f;
	};

	static void splitFilenameAtWildCard(
		const std::string& filename, std::string& filenameBeforeWildCard, std::string& filenameAfterWildCard
	);

	static std::shared_ptr<G3DTexture> fromFile(
		Gpu::Device& device,
		const std::string& filename,
		std::optional<Gpu::Format> desiredFormat,
		Dimension dimension,
		const Settings& settings
	);
	static std::shared_ptr<G3DTexture> fromFile(
		Gpu::Device& device,
		const std::string filename[6],
		std::optional<Gpu::Format> desiredFormat,
		Dimension dimension,
		const Settings& settings
	);
	static std::shared_ptr<G3DTexture> fromTwoFiles(
		Gpu::Device& device,
		const std::string& filename,
		const std::string& alphaFilename,
		Gpu::Format desiredFormat,
		const Settings& settings
	);
	static std::shared_ptr<G3DTexture> fromMemory(
		Gpu::Device& device,
		const uint8_t* const* bytes,
		Gpu::Format bytesFormat,
		int width,
		int height,
		std::optional<Gpu::Format> desiredFormat,
		Dimension dimension,
		const Settings& settings
	);
	static std::shared_ptr<G3DTexture> fromGImage(
		Gpu::Device& device,
		const G3D::GImage& image,
		std::optional<Gpu::Format> desiredFormat,
		const Settings& settings
	);
	static std::shared_ptr<G3DTexture> createEmpty(Gpu::Device& device, int width, int height);

	static void scaleImage(
		int components, int widthin, int heightin, const uint8_t* datain, int widthout, int heightout, uint8_t* dataout
	);

	G3DTexture(const G3DTexture&) = delete;
	G3DTexture& operator=(const G3DTexture&) = delete;
	~G3DTexture();

	Gpu::TextureBinding binding() const { return {texture, sampler}; }

	bool opaque() const { return format == Gpu::Format::Rgb8 || format == Gpu::Format::Luminance8; }

	int texelWidth() const { return width; }

	int texelHeight() const { return height; }

	G3D::Rect2D rect2DBounds() const { return G3D::Rect2D::xywh(0, 0, (float) width, (float) height); }

	size_t sizeInMemory() const;

	static size_t sizeOfAllTexturesInMemory();

	std::shared_ptr<G3DTexture> alphaOnlyVersion() const;

private:
	G3DTexture(
		Gpu::Device& device,
		std::span<const uint8_t* const> faces,
		Gpu::Format bytesFormat,
		int width,
		int height,
		Gpu::Format format,
		const Settings& settings
	);
	G3DTexture(const G3DTexture& source, Gpu::Texture texture);

	Gpu::Device& device;
	Gpu::Texture texture;
	Gpu::SamplerDesc sampler;
	int width;
	int height;
	Gpu::Format format;
	InterpolateMode interpolate;
	Dimension dimension;
	std::shared_ptr<const G3DTexture> source;
};

} // namespace RBX::Render

#endif // RENDERLIB_G3DTEXTURE_H
