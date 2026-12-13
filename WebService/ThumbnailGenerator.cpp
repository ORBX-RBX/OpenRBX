#include "ThumbnailGenerator.h"

#include "appdraw/AdornG3D.h"
#include "gpu/Device.h"
#include "gpu/Lavapipe.h"
#include "gui/GuiDraw.h"
#include "rbxgraphics/TextureProxyBase.h"
#include "rbxview/View.h"
#include "renderlib/G3DRenderDevice.h"
#include "renderlib/Mesh.h"
#include "script/Script.h"
#include "script/ScriptContext.h"
#include "util/ContentProvider.h"
#include "util/Name.h"
#include "util/RunStateOwner.h"
#include "util/base64.hpp"
#include "util/standardout.h"
#include "v8datamodel/DataModel.h"
#include "v8datamodel/Lighting.h"
#include "v8datamodel/ModelInstance.h"
#include "v8datamodel/Selection.h"
#include "v8datamodel/Workspace.h"

#include <G3D/BinaryOutput.h>
#include <G3D/GImage.h>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <exception>
#include <memory>
#include <mutex>
#include <span>
#include <sstream>
#include <thread>
#include <vector>

const char sThumbnailGenerator[] = "ThumbnailGenerator";

static std::mutex deviceMutex;

static RBX::Reflection::BoundFuncDesc<ThumbnailGenerator, std::string(std::string, int, int, bool), 4> clickFunction(
	&ThumbnailGenerator::click,
	"Click",
	"fileType",
	"width",
	"height",
	"hideSky",
	RBX::Reflection::FunctionDescriptor::NeedTrustedCaller
);

static RBX::Reflection::BoundFuncDesc<ThumbnailGenerator, std::string(std::string, std::string, int, int), 4>
	clickTextureFunction(
		&ThumbnailGenerator::clickTexture,
		"ClickTexture",
		"textureId",
		"fileType",
		"width",
		"height",
		RBX::Reflection::FunctionDescriptor::NeedTrustedCaller
	);

ThumbnailGenerator::ThumbnailGenerator() = default;

static RBX::Gpu::Device& softwareDevice()
{
	static const std::unique_ptr<RBX::Gpu::Device> device = RBX::Gpu::createDevice({.driver = RBX::Gpu::lavapipe()});
	return *device;
}

namespace {

struct RenderTarget
{
	RBX::Gpu::Device& device;
	RBX::Gpu::Target target;

	RenderTarget(RBX::Gpu::Device& device, int cx, int cy)
		: device(device), target(device.createTarget({static_cast<uint32_t>(cx), static_cast<uint32_t>(cy), 1}))
	{
	}

	RenderTarget(const RenderTarget&) = delete;
	RenderTarget& operator=(const RenderTarget&) = delete;

	~RenderTarget() { device.destroy(target); }
};

} // namespace

static void waitForContent()
{
	while (!RBX::ContentProvider::singleton().isRequestQueueEmpty()) {
		std::this_thread::yield();
	}
}

std::string ThumbnailGenerator::clickTexture(std::string textureId, std::string fileType, int cx, int cy)
{
	try {
		RBX::StandardOut::singleton()->print(
			RBX::MESSAGE_INFO,
			"ThumbnailGenerator::clickTexture(%s, %s, %d, %d)",
			textureId.c_str(),
			fileType.c_str(),
			cx,
			cy
		);

		RBX::ContentProvider::singleton().getContent(textureId);

		G3D::BinaryOutput binaryOutput;
		binaryOutput.setEndian(G3D::G3D_LITTLE_ENDIAN);

		G3D::GImage::Format format = G3D::GImage::stringToFormat(fileType);

		std::scoped_lock lock(deviceMutex);

		RBX::Gpu::Device& device = softwareDevice();
		RenderTarget target(device, cx, cy);

		RBX::Render::Mesh::makeVAR();

		{
			RBX::Render::Mesh::varDirty = true;
			RBX::Render::G3DRenderDevice renderDevice(device);
			renderDevice.init(
				{.target = target.target,
				 .width = static_cast<uint32_t>(cx),
				 .height = static_cast<uint32_t>(cy),
				 .alpha = true}
			);
			renderDevice.beginFrame();

			RBX::Gpu::Pass clear;
			clear.target = target.target;
			device.render(clear);

			renderDevice.pushState();
			renderDevice.push2D();

			renderDevice.setProjectionMatrix(G3D::Matrix4::orthogonalProjection(0, cx, 0, cy, -1, 1));

			{
				RBX::AdornG3D a(&renderDevice);
				RBX::GuiDrawImage di;
				if (di.setImage(&a, RBX::TextureId(textureId))) {
					RBX::Rect r(0, 0, cx, cy);
					di.render2d(&a, true, r, RBX::Widget::NOTHING);
				}
			}

			renderDevice.pop2D();
			renderDevice.popState();
			renderDevice.endFrame();

			G3D::GImage image(cx, cy, 4);
			device.read(
				target.target, std::as_writable_bytes(std::span(image.byte(), static_cast<size_t>(cx) * cy * 4))
			);
			G3D::GImage::flipRGBAVertical(image.byte(), image.byte(), image.width, image.height);
			image.encode(format, binaryOutput);

			renderDevice.cleanup();
		}

		int size = binaryOutput.size();
		std::string result;
		result.resize(size);
		memcpy(const_cast<char*>(result.c_str()), binaryOutput.getCArray(), size);

		std::stringstream encodedResult;

		std::ostreambuf_iterator<char> _Out(encodedResult);
		int state = 0;
		base64<char>().put(result.begin(), result.end(), _Out, state, base64<char>::noline());

		RBX::StandardOut::singleton()->print(RBX::MESSAGE_INFO, "ThumbnailGenerator::click() success");

		return encodedResult.str();
	}
	catch (std::exception& exp) {
		RBX::StandardOut::singleton()->print(RBX::MESSAGE_ERROR, exp);
		throw;
	}
}

std::string ThumbnailGenerator::click(std::string fileType, int cx, int cy, bool hideSky)
{
	try {
		RBX::StandardOut::singleton()->print(
			RBX::MESSAGE_INFO,
			"ThumbnailGenerator::click(%s, %d, %d, %s)",
			fileType.c_str(),
			cx,
			cy,
			hideSky ? "true" : "false"
		);

		G3D::BinaryOutput binaryOutput;
		binaryOutput.setEndian(G3D::G3D_LITTLE_ENDIAN);

		doClick(fileType, cx, cy, hideSky, nullptr);

		waitForContent();

		doClick(fileType, cx, cy, hideSky, &binaryOutput);

		int size = binaryOutput.size();
		std::string result;
		result.resize(size);
		memcpy(const_cast<char*>(result.c_str()), binaryOutput.getCArray(), size);

		std::stringstream encodedResult;

		std::ostreambuf_iterator<char> _Out(encodedResult);
		int state = 0;
		base64<char>().put(result.begin(), result.end(), _Out, state, base64<char>::noline());

		RBX::StandardOut::singleton()->print(RBX::MESSAGE_INFO, "ThumbnailGenerator::click() success");

		return encodedResult.str();
	}
	catch (std::exception& exp) {
		RBX::StandardOut::singleton()->print(RBX::MESSAGE_ERROR, exp);
		throw;
	}
}

void ThumbnailGenerator::doClick(std::string fileType, int cx, int cy, bool hideSky, G3D::BinaryOutput* binaryOutput)
{
	G3D::GImage::Format format = G3D::GImage::stringToFormat(fileType);
	bool alphaChannel = false;

	if (hideSky) {
		RBX::Lighting* lighting = RBX::ServiceProvider::create<RBX::Lighting>(this);
		lighting->suppressSky(true);
		if (format == G3D::GImage::PNG) {
			alphaChannel = true;
			lighting->setClearColor(G3D::Color4(0, 0, 0, 0));
		}
		else {
			lighting->setClearColor(G3D::Color4(1, 1, 1, 1));
		}

		RBX::ServiceProvider::find<RBX::Workspace>(this)->setImageServerView(G3D::Rect2D::xywh(0, 0, cx, cy));
	}

	std::scoped_lock lock(deviceMutex);

	RBX::Gpu::Device& device = softwareDevice();
	RenderTarget target(device, cx, cy);

	RBX::Render::Mesh::makeVAR();

	RBX::Render::Mesh::varDirty = true;
	RBX::Render::G3DRenderDevice renderDevice(device);
	renderDevice.init(
		{.target = target.target,
		 .width = static_cast<uint32_t>(cx),
		 .height = static_cast<uint32_t>(cy),
		 .alpha = alphaChannel}
	);

	std::unique_ptr<RBX::ViewBase> rbxView(
		new RBX::View::View(RBX::shared_from(static_cast<RBX::DataModel*>(getParent())), device)
	);

	rbxView->updateSettings(100, 100, false, 10);

	renderDevice.beginFrame();
	rbxView->render(&renderDevice);
	renderDevice.endFrame();

	std::vector<std::byte> pixels(static_cast<size_t>(cx) * cy * 4);
	device.read(target.target, pixels);

	G3D::GImage image(cx, cy, alphaChannel ? 4 : 3);
	for (size_t i = 0; i < pixels.size() / 4; i++) {
		std::memcpy(image.byte() + i * image.channels, pixels.data() + i * 4, image.channels);
	}

	double s = renderDevice.getLightSaturation();
	if (s != 1.0) {
		G3D::uint8 L[256];
		for (int i = 255; i >= 0; --i) {
			L[i] = G3D::iMin(255, G3D::iRound(i * s));
		}

		int N = image.width * image.height * image.channels;
		int stride = alphaChannel ? 4 : 3;
		for (int i = 0; i < N; i += stride) {
			for (int c = 0; c < 3; ++c) {
				image.byte()[i + c] = L[image.byte()[i + c]];
			}
		}
	}

	if (binaryOutput) {
		image.encode(format, *binaryOutput);
	}
	else if (hideSky) {
		RBX::ServiceProvider::find<RBX::Workspace>(this)->setImageServerView(G3D::Rect2D::xywh(0, 0, cx, cy));
	}

	renderDevice.cleanup();
}

template void RBX::Name::callDoDeclare<sThumbnailGenerator>();
template const RBX::Name& RBX::Name::doDeclare<sThumbnailGenerator>();
template void RBX::Name::callDoDeclare<RBX::sLighting>();
template const RBX::Name& RBX::Name::doDeclare<RBX::sLighting>();
template void RBX::Name::callDoDeclare<RBX::sRunService>();
template const RBX::Name& RBX::Name::doDeclare<RBX::sRunService>();
template void RBX::Name::callDoDeclare<RBX::sModel>();
template const RBX::Name& RBX::Name::doDeclare<RBX::sModel>();
template void RBX::Name::callDoDeclare<RBX::sSelection>();
template const RBX::Name& RBX::Name::doDeclare<RBX::sSelection>();
template void RBX::Name::callDoDeclare<RBX::sScriptContext>();
template const RBX::Name& RBX::Name::doDeclare<RBX::sScriptContext>();
template void RBX::Name::callDoDeclare<RBX::sScript>();
template const RBX::Name& RBX::Name::doDeclare<RBX::sScript>();
template void RBX::Name::callDoDeclare<RBX::sLocalScript>();
template const RBX::Name& RBX::Name::doDeclare<RBX::sLocalScript>();
template void RBX::Name::callDoDeclare<RBX::sWorkspace>();
template const RBX::Name& RBX::Name::doDeclare<RBX::sWorkspace>();

template const RBX::FactoryProduct<ThumbnailGenerator, RBX::Instance, sThumbnailGenerator>::Creator
	RBX::FactoryProduct<ThumbnailGenerator, RBX::Instance, sThumbnailGenerator>::creator;
template const RBX::FactoryProduct<RBX::Lighting, RBX::Instance, RBX::sLighting>::Creator
	RBX::FactoryProduct<RBX::Lighting, RBX::Instance, RBX::sLighting>::creator;
template const RBX::FactoryProduct<RBX::RunService, RBX::Instance, RBX::sRunService>::Creator
	RBX::FactoryProduct<RBX::RunService, RBX::Instance, RBX::sRunService>::creator;
template const RBX::FactoryProduct<RBX::ModelInstance, RBX::PVInstance, RBX::sModel>::Creator
	RBX::FactoryProduct<RBX::ModelInstance, RBX::PVInstance, RBX::sModel>::creator;
template const RBX::FactoryProduct<RBX::Selection, RBX::Instance, RBX::sSelection>::Creator
	RBX::FactoryProduct<RBX::Selection, RBX::Instance, RBX::sSelection>::creator;
template const RBX::FactoryProduct<RBX::ScriptContext, RBX::Instance, RBX::sScriptContext>::Creator
	RBX::FactoryProduct<RBX::ScriptContext, RBX::Instance, RBX::sScriptContext>::creator;
template const RBX::FactoryProduct<RBX::Script, RBX::Instance, RBX::sScript>::Creator
	RBX::FactoryProduct<RBX::Script, RBX::Instance, RBX::sScript>::creator;
template const RBX::FactoryProduct<RBX::LocalScript, RBX::Script, RBX::sLocalScript>::Creator
	RBX::FactoryProduct<RBX::LocalScript, RBX::Script, RBX::sLocalScript>::creator;
