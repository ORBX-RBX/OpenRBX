// clang-format off
#include <OgreAnimation.h>
#include <OgreCamera.h>
#include <OgreRenderSystem.h>
#include <OgreRenderTarget.h>
#include <OgreSceneManager.h>
#include <OgreStringConverter.h>
#include <OgreTimer.h>
// clang-format on

#include "RobloxWnd.h"

#include "LogManager.h"
#include "RenderSettings.h"
#include "View.h"
#include "Workspace.h"
#include "appdraw/AdornG3D.h"
#include "appdraw/AdornRbxGfx.h"
#include "appdraw/RbxEntity.h"
#include "appdraw/RbxSceneManager.h"
#include "appdraw/RbxSceneNode.h"
#include "appdraw/VisualEngine.h"
#include "network/Players.h"
#include "platform/Video.h"
#include "rbxview/View.h"
#include "reflection/enumconverter.h"
#include "renderlib/G3DRenderDevice.h"
#include "renderlib/G3DTexture.h"
#include "renderlib/G3DVARArea.h"
#include "renderlib/Mesh.h"
#include "renderlib/Profiler.h"
#include "renderlib/RenderStats.h"
#include "renderlibnew/Chunk.h"
#include "util/FrameInterpolator.h"
#include "util/RunStateOwner.h"
#include "util/Timer.h"
#include "util/Utilities.h"
#include "util/scopedassign.h"
#include "util/standardout.h"
#include "v8datamodel/Camera.h"
#include "v8datamodel/GlobalSettings.h"
#include "v8datamodel/Stats.h"
#include "v8datamodel/TimeState.h"
#include "v8datamodel/UserController.h"

#include <algorithm>
#include <bit>
#include <cstdio>
#include <mutex>
#include <set>
#include <stdexcept>
#include <vector>

static std::mutex throttleMutex;

static std::set<CRobloxWnd*> idleWindows;
static constexpr double kTargetFramePeriod = 1.0 / 120.0;
static double nextPacedFrameTime = 0.0;

class RenderFrame
{
public:
	RenderFrame(RBX::DataModel* dataModel)
	{
		dataModel->timeState->fpsStopwatch.tick();
		dataModel->timeState->fpsStopwatch.tock();

		if (RBX::RunService* runService = dataModel->find<RBX::RunService>()) {
			RBX::FrameInterpolator::beginRender(
				runService->getStepCount(), runService->getStepTime(), runService->getPeriod()
			);
		}
	}

	~RenderFrame() { RBX::FrameInterpolator::endRender(); }
};

class ScopedStopwatch
{
public:
	ScopedStopwatch(G3D::Stopwatch& stopwatch) : m_stopwatch(&stopwatch) { stopwatch.tick(); }

	~ScopedStopwatch() { m_stopwatch->tock(); }

private:
	G3D::Stopwatch* m_stopwatch;
};

static void runViewValid(RBX::DataModel* dataModel, RBX::IRunView* runView)
{
	if (dataModel) {
		dataModel->create<RBX::RunService>()->runViewValid(runView);
	}
}

static void removeRunView(RBX::DataModel* dataModel, RBX::IRunView* runView)
{
	if (dataModel) {
		dataModel->create<RBX::RunService>()->removeRunView(runView);
	}
}

void CRobloxWnd::resizeRbxGfx(int cx, int cy)
{
	if (m_visualEngine) {
		Ogre::RenderWindow* window = m_visualEngine->m_renderWindow;
		Ogre::Camera* camera = m_visualEngine->m_camera;
		window->resize(cx, cy);
		window->windowMovedOrResized();

		if (camera) {
			if (cy != 0) {
				camera->setAspectRatio(Ogre::Real(window->getWidth()) / Ogre::Real(window->getHeight()));
			}
			camera->yaw(Ogre::Radian(0.0f));
		}
	}
}

void CRobloxWnd::createRbxGfxView()
{
	m_view.reset(new RBX::ViewNew::View(m_dataModel, m_video.device()));
	m_adorn.reset(new RBX::AdornRbxGfx(m_visualEngine));
}

void CRobloxWnd::buildGui()
{
	m_dataModel->buildGui(m_adorn.get());
}

void CRobloxWnd::setActive(bool active)
{
	if (!active && m_userInput) {
		m_userInput->releaseMouse();
	}
}

void CRobloxWnd::raiseViewport()
{
	m_window->setFocusable(true);
	m_window->raise();
}

void CRobloxWnd::OnSetFocus()
{
	raiseViewport();
	if (m_userInput) {
		m_userInput->setFocused(true);
	}
}

void CRobloxWnd::OnKillFocus()
{
	swapBuffers();
	if (m_userInput) {
		m_userInput->setFocused(false);
		m_userInput->releaseMouse();
	}
}

void CRobloxWnd::onEvent(const RBX::Platform::Event& event)
{
	using Type = RBX::Platform::Event::Type;

	if (m_host.preTranslateEvent(event) || event.repeat) {
		return;
	}

	switch (event.type) {
	case Type::Resized:
		OnSize(viewWidth(), viewHeight());
		updateOverlay();
		InvalidateRunView();
		break;
	case Type::Exposed:
		InvalidateRunView();
		break;
	case Type::CloseRequested:
		m_host.requestClose();
		break;
	case Type::FocusGained:
	case Type::FocusLost:
		m_host.focusChanged(event.type == Type::FocusGained);
		if (m_userInput) {
			m_userInput->processEvent(event);
		}
		break;
	case Type::ButtonDown:
		m_host.takeFocus();
		[[fallthrough]];
	default:
		if (m_userInput) {
			m_userInput->processEvent(event);
		}
		break;
	}
}

int CRobloxWnd::viewWidth() const
{
	return std::max(m_window->width() - m_insetRight, 0);
}

int CRobloxWnd::viewHeight() const
{
	return std::max(m_window->height() - m_insetBottom, 0);
}

void CRobloxWnd::setInsets(int right, int bottom)
{
	if (right == m_insetRight && bottom == m_insetBottom) {
		return;
	}

	m_insetRight = right;
	m_insetBottom = bottom;
	if (m_created) {
		OnSize(viewWidth(), viewHeight());
		updateOverlay();
		InvalidateRunView();
	}
}

void CRobloxWnd::setOverlay(Overlay* overlay)
{
	m_overlay = overlay;
	if (m_created) {
		updateOverlay();
		InvalidateRunView();
	}
}

void CRobloxWnd::destroyOverlay()
{
	if (!m_overlayDevice) {
		return;
	}

	RBX::Gpu::Device& device = m_video.device();
	device.setOverlays(m_window->swapchain(), {});
	RBX::Gpu::Target target = m_overlayDevice->window().target;
	m_overlayAdorn.reset();
	m_overlayDevice.reset();
	device.destroy(target);
}

void CRobloxWnd::updateOverlay()
{
	if (!m_created) {
		return;
	}

	const int width = viewWidth();
	const int height = m_insetBottom;
	if (!m_overlay || width <= 0 || height <= 0) {
		destroyOverlay();
		return;
	}

	RBX::Gpu::Device& device = m_video.device();
	RBX::Render::G3DRenderDevice::Window window;
	if (m_overlayDevice) {
		window = m_overlayDevice->window();
		if (window.width != static_cast<uint32_t>(width) || window.height != static_cast<uint32_t>(height)) {
			device.setOverlays(m_window->swapchain(), {});
			device.destroy(window.target);
			window.width = width;
			window.height = height;
			window.target = device.createTarget({window.width, window.height, window.samples});
			m_overlayDevice->notifyResize(window);
		}
	}
	else {
		window.width = width;
		window.height = height;
		window.target = device.createTarget({window.width, window.height, window.samples});
		m_overlayDevice.reset(new RBX::Render::G3DRenderDevice(device));
		m_overlayDevice->init(window);
		m_overlayAdorn.reset(new RBX::AdornG3D(m_overlayDevice.get()));
	}
	m_overlayDevice->setViewport(G3D::Rect2D::xywh(0, 0, width, height));

	const RBX::Gpu::Overlay overlay = {window.target, 0, viewHeight()};
	device.setOverlays(m_window->swapchain(), std::span(&overlay, 1));
}

void CRobloxWnd::renderOverlay()
{
	if (!m_overlay || !m_overlayDevice) {
		return;
	}

	m_overlayDevice->beginFrame();
	m_overlayDevice->push2D();
	try {
		m_overlay->render(m_overlayAdorn.get());
	}
	catch (std::exception& e) {
		RBX::StandardOut::singleton()->print(RBX::MESSAGE_ERROR, e);
	}
	m_overlayDevice->pop2D();
	m_overlayDevice->endFrame();
}

void CRobloxWnd::AdjustThrottle(double frameRate)
{
	std::scoped_lock lock(throttleMutex);
	m_throttle = frameRate;
}

void CRobloxWnd::createRenderDevice(int width, int height)
{
	RBX::Gpu::Device& device = m_video.device();

	RBX::Render::G3DRenderDevice::Window window;
	window.samples = std::bit_floor(device.sampleCounts() & ((static_cast<uint32_t>(aaSamples) << 1) - 1));
	window.alpha = m_alpha;

	if (width > 0 && height > 0) {
		window.width = width;
		window.height = height;
		window.target = device.createTarget({window.width, window.height, window.samples});
	}

	m_renderDevice.reset(new RBX::Render::G3DRenderDevice(device));
	m_renderDevice->init(window);

	RBX::Render::SpecData::adapter = device.adapter();
	if (m_alpha) {
		m_renderDevice->enableAlphaWrite();
	}
}

void CRobloxWnd::destroyRenderDevice()
{
	if (m_renderDevice.get()) {
		RBX::Gpu::Target target = m_renderDevice->window().target;
		m_renderDevice->cleanup();
		m_renderDevice.reset();
		if (target) {
			m_video.device().destroy(target);
		}
	}
}

void CRobloxWnd::destroyGraphics()
{
	destroyOverlay();
	m_adorn.reset();
	destroyRenderDevice();
	m_swapPending = false;

	if (m_visualEngine) {
		delete m_visualEngine;
		m_visualEngine = nullptr;
	}
}

void CRobloxWnd::swapBuffers()
{
	if (m_swapPending) {
		m_swapPending = false;
		try {
			ScopedStopwatch timer(m_view->getRenderStats().swapBuffer);
			m_video.device().present(m_window->swapchain(), m_renderDevice->window().target);
		}
		catch (std::exception& e) {
			RBX::StandardOut::singleton()->print(RBX::MESSAGE_ERROR, e);
		}
	}
}

CRobloxWnd::CRobloxWnd(bool alpha, Host& host, RBX::Platform::Video& video, UserInput::Host& inputHost)
	: m_workspace(nullptr), m_firstFrame(true), m_alpha(alpha), m_rendering(false), m_swapPending(false),
	  m_swapImmediately(true), m_throttle(666.0), m_profiler(new RBX::Profiling::CodeProfiler("Render")), m_host(host),
	  m_video(video), m_inputHost(inputHost), m_visualEngine(nullptr), m_overlay(nullptr), m_insetRight(0),
	  m_insetBottom(0), m_paintPending(false), m_created(false)
{
	m_fallbackCount = 0;
	m_graphicsMode = CRenderSettings::singleton().getLatchedGraphicsMode();
	if (m_graphicsMode == CRenderSettings::c_graphicsModeAutomatic) {
		m_graphicsMode = CRenderSettings::c_graphicsModeOgre;
	}
}

CRobloxWnd::~CRobloxWnd()
{
	OnDestroy();
}

void CRobloxWnd::InvalidateRunView()
{
	if (m_created && !m_paintPending.exchange(true)) {
		m_host.post([this]() { OnPaint(); });
	}
}

void CRobloxWnd::applyThrottle()
{
	double frameRate;
	{
		std::scoped_lock lock(throttleMutex);
		if (m_throttle == 666.0) {
			return;
		}
		frameRate = m_throttle;
		m_throttle = 666.0;
	}

	if (m_view.get() == nullptr || m_dataModel == nullptr) {
		return;
	}

	RBX::DataModel::Lock lock(m_dataModel);

	float shadingQuality = m_view->getShadingQuality();
	float meshDetail = m_view->getMeshDetail();
	if (frameRate < -0.01) {
		shadingQuality *= 0.8f;
		meshDetail *= 0.8f;
	}
	else if (frameRate > 0.002) {
		shadingQuality = shadingQuality * 1.05f + 1.0f;
		meshDetail = meshDetail * 1.05f + 1.0f;
	}

	shadingQuality = std::min(shadingQuality, CRenderSettings::singleton().getMaxShadingQuality());
	shadingQuality = std::max(shadingQuality, CRenderSettings::singleton().getMinShadingQuality());
	meshDetail = std::min(meshDetail, CRenderSettings::singleton().getMaxMeshDetail());
	meshDetail = std::max(meshDetail, CRenderSettings::singleton().getMinMeshDetail());

	if (m_dataModel->getWorkspace() && m_dataModel->getWorkspace()->getCamera()) {
		const G3D::CoordinateFrame& cameraFrame = m_dataModel->getWorkspace()->getCamera()->getCameraCoordinateFrame();
		float distance =
			(cameraFrame.translation - m_dataModel->getWorkspace()->getCamera()->getCameraFocus().translation).length();
		if (m_visualEngine != nullptr &&
			!Ogre::ogreRoot->getRenderSystem()->getCapabilities()->hasCapability(Ogre::RSC_VERTEX_PROGRAM)) {
			RBX::ViewBase::getShadowsEnabled() = false;
		}
		m_view->updateSettings(shadingQuality, meshDetail, RBX::ViewBase::getShadowsEnabled(), distance);
	}
}

void CRobloxWnd::OnTimer()
{
	swapBuffers();
	applyThrottle();
}

void CRobloxWnd::createRbxGfx(int cx, int cy)
{
	int videoMemory = Ogre::getVideoMemorySize(m_video.device());
	m_visualEngine = new Ogre::VisualEngine();
	if (RBX::ViewBase::getShadowsEnabled()) {
		m_visualEngine->m_largeVertexBufferOverride = 0;
	}

	try {
		int antialiasing;
		switch (CRenderSettings::singleton().m_antialiasingMode) {
		case CRenderSettings::c_antialiasingModeAutomatic:
			antialiasing = videoMemory < 100000000 ? 2 : 0;
			break;
		case CRenderSettings::c_antialiasingModeOn:
			antialiasing = 0;
			break;
		default:
			RBX::StandardOut::singleton()->print(RBX::MESSAGE_INFO, "Unknown antialiasing mode");
			[[fallthrough]];
		case CRenderSettings::c_antialiasingModeOff:
			antialiasing = 2;
			break;
		}

		m_visualEngine->initialise(
			m_video.device(),
			std::to_string(m_window->swapchain().index),
			cx,
			cy,
			antialiasing,
			LogManager::getMainLogManger()->MakeLogFileName("gfx")
		);
	}
	catch (std::exception& e) {
		if (m_fallbackCount == 0 &&
			CRenderSettings::singleton().getLatchedGraphicsMode() == CRenderSettings::c_graphicsModeAutomatic) {
			m_fallbackCount++;
			RBX::StandardOut::singleton()->print(RBX::MESSAGE_WARNING, "OGRE error: \"%s\". Trying G3D.", e.what());
			m_graphicsMode = CRenderSettings::c_graphicsModeG3D;
			createG3D(cx, cy);
			return;
		}
		throw std::runtime_error("Graphics failed to initialize");
	}

	Ogre::frameRateManagerEnabled =
		CRenderSettings::singleton().m_frameRateManagerMode != CRenderSettings::c_frameRateManagerModeOff;

	bool bevels;
	switch (CRenderSettings::singleton().m_bevelMode) {
	case CRenderSettings::c_bevelModeAutomatic:
		bevels = videoMemory >= 100000000 && !m_visualEngine->m_softwareVertexProcessing;
		break;
	case CRenderSettings::c_bevelModeOn:
		bevels = true;
		break;
	default:
		bevels = false;
		break;
	}
	RBX::ViewNew::setBevelsEnabled(bevels);

	Ogre::Animation::setDefaultInterpolationMode(Ogre::Animation::IM_LINEAR);
	Ogre::Animation::setDefaultRotationInterpolationMode(Ogre::Animation::RIM_LINEAR);
	m_visualEngine->m_sceneManager->setAmbientLight(Ogre::ColourValue(0.5f, 0.5f, 0.5f));
	m_visualEngine->m_camera->setPosition(0.0f, 50.0f, 200.0f);
	m_visualEngine->m_camera->lookAt(0.0f, 50.0f, 0.0f);
}

void CRobloxWnd::createG3D(int width, int height)
{
	try {
		m_window->swapchain();
	}
	catch (std::exception&) {
		if (CRenderSettings::singleton().getLatchedGraphicsMode() == CRenderSettings::c_graphicsModeAutomatic) {
			CRenderSettings::singleton().setGraphicsMode(CRenderSettings::c_graphicsModeOgre);
			RBX::GlobalSettings::singleton()->saveState();
			m_host.warning(
				"Ventus",
				"There has been an error in graphics initialization. Ventus has made changes to your setting which "
				"will take effect after you restart. Please restart Ventus and try again."
			);
			m_host.quit();
			throw;
		}
		throw std::runtime_error("Graphics failed to initialize");
	}

	try {
		createRenderDevice(width, height);
	}
	catch (std::exception& e) {
		if (m_fallbackCount == 0 &&
			CRenderSettings::singleton().getLatchedGraphicsMode() == CRenderSettings::c_graphicsModeAutomatic) {
			m_fallbackCount++;
			RBX::StandardOut::singleton()->print(RBX::MESSAGE_WARNING, "G3D failed: \"%s\". Trying OGRE.", e.what());
			m_graphicsMode = CRenderSettings::c_graphicsModeOgre;
			createRbxGfx(width, height);
		}
		else {
			throw std::runtime_error("Graphics failed to initialize");
		}
	}
}

bool CRobloxWnd::create()
{
	try {
		m_window = std::make_unique<RBX::Platform::Window>(m_video);
		m_window->setListener(this);
		m_host.attach(*m_window);

		if (m_graphicsMode == CRenderSettings::c_graphicsModeG3D) {
			createG3D(viewWidth(), viewHeight());
		}
		else {
			createRbxGfx(viewWidth(), viewHeight());
		}
	}
	catch (std::exception& e) {
		m_host.warning("Ventus", std::string("Unable to run Ventus.\n\n") + e.what());
		return false;
	}

	idleWindows.insert(this);
	m_created = true;
	OnSize(viewWidth(), viewHeight());
	updateOverlay();
	return true;
}

void CRobloxWnd::resizeG3D(int cx, int cy)
{
	if (m_renderDevice.get()) {
		RBX::Render::G3DRenderDevice::Window window = m_renderDevice->window();
		if (window.width != static_cast<uint32_t>(cx) || window.height != static_cast<uint32_t>(cy)) {
			RBX::Gpu::Device& device = m_video.device();

			m_swapPending = false;
			if (window.target) {
				device.destroy(window.target);
			}
			window.width = cx;
			window.height = cy;
			window.target = device.createTarget({window.width, window.height, window.samples});
			m_renderDevice->notifyResize(window);
		}
		G3D::Rect2D viewport = G3D::Rect2D::xywh(0, 0, m_renderDevice->width(), m_renderDevice->height());
		m_renderDevice->setViewport(viewport);
		m_swapImmediately = true;
	}
}

void CRobloxWnd::OnSize(int cx, int cy)
{
	if (cx > 0 && cy > 0 && cx <= 0x2000 && cy <= 0x2000) {
		try {
			if (m_graphicsMode == CRenderSettings::c_graphicsModeG3D) {
				resizeG3D(cx, cy);
			}
			else {
				resizeRbxGfx(cx, cy);
			}
		}
		catch (std::exception& e) {
			RBX::StandardOut::singleton()->print(RBX::MESSAGE_ERROR, e);
		}
	}
}

void CRobloxWnd::createG3DView()
{
	m_view.reset(new RBX::View::View(m_dataModel, m_video.device()));
	m_adorn.reset(new RBX::AdornG3D(m_renderDevice.get()));
}

void CRobloxWnd::renderG3D(bool draw2d)
{
	m_renderDevice->pushState();
	try {
		RBX::DataModel::Lock lock(m_dataModel);
		RenderFrame frame(m_dataModel.get());
		m_view->render(m_renderDevice.get());
		ScopedStopwatch timer(m_view->getRenderStats().render2D);
		m_dataModel->renderPass3dAdorn(m_adorn.get());
		if (draw2d) {
			m_renderDevice->push2D();
			if (m_userInput) {
				m_userInput->setCursorRaster({
					.alphaTest = m_renderDevice->alphaTest(),
					.alphaReference = static_cast<float>(m_renderDevice->alphaTestReference()),
					.multisampled = m_renderDevice->window().samples > 1,
				});
			}
			m_dataModel->renderPass2d(m_adorn.get(), this);
			m_renderDevice->pop2D();
		}
	}
	catch (std::exception& e) {
		RBX::StandardOut::singleton()->print(RBX::MESSAGE_ERROR, e);
	}
	runViewValid(m_dataModel.get(), this);
	m_renderDevice->popState();
}

void CRobloxWnd::renderRbxGfx(bool draw2d)
{
	if (RBX::Network::Players::findLocalCharacter(m_dataModel.get()) == nullptr) {
		Ogre::frameRateManagerEnabled = false;
	}
	else {
		Ogre::frameRateManagerEnabled =
			CRenderSettings::singleton().m_frameRateManagerMode != CRenderSettings::c_frameRateManagerModeOff;
	}

	Ogre::Timer timer;
	float milliseconds;
	{
		ScopedStopwatch cpuTimer(m_view->getRenderStats().cpuRenderTotal);
		timer.reset();
		RBX::DataModel::Lock lock(m_dataModel);
		RenderFrame frame(m_dataModel.get());
		if (m_userInput) {
			Ogre::RenderSystem* renderSystem = Ogre::ogreRoot->getRenderSystem();
			m_userInput->setCursorRaster({
				.offset = G3D::Vector2(0.0f, 1.0f),
				.pixelCenter = G3D::Vector2(
					0.5f + renderSystem->getHorizontalTexelOffset(), 0.5f + renderSystem->getVerticalTexelOffset()
				),
				.multisampled = m_visualEngine->m_antialiasing == 1,
				.linearResample = true,
			});
		}
		const char* phase = "renderPass2d";
		try {
			m_dataModel->renderPass2d(m_adorn.get(), this);
			phase = "renderPass3dAdorn";
			m_dataModel->renderPass3dAdorn(m_adorn.get());
			phase = "prepareRenderPass";
			m_adorn->prepareRenderPass();
			phase = "view->render";
			try {
				m_view->render(m_visualEngine);
			}
			catch (...) {
				m_adorn->finishRenderPass();
				throw;
			}
			phase = "finishRenderPass";
			m_adorn->finishRenderPass();
		}
		catch (const std::exception& e) {
			RBX::StandardOut::singleton()->print(RBX::MESSAGE_ERROR, "renderRbxGfx[%s]: %s", phase, e.what());
			throw;
		}
		milliseconds = timer.getMilliseconds();
	}

	if (Ogre::frameRateManagerEnabled) {
		m_visualEngine->getFrameRateManager().getFrame(0).m_frameTime = milliseconds;
	}

	ScopedStopwatch render2DTimer(m_view->getRenderStats().render2D);
	runViewValid(m_dataModel.get(), this);
}

void CRobloxWnd::render(bool draw2d)
{
	if (m_rendering || !m_dataModel) {
		return;
	}

	RBX::ScopedAssign<bool> rendering(m_rendering, true);
	if (!m_view.get()) {
		runViewValid(m_dataModel.get(), this);
	}
	else if (m_graphicsMode == CRenderSettings::c_graphicsModeG3D) {
		renderG3D(draw2d);
	}
	else {
		renderRbxGfx(draw2d);
	}
}

bool CRobloxWnd::paintRbxGfx()
{
	renderOverlay();
	render(true);
	return true;
}

bool CRobloxWnd::paintG3D()
{
	if (!m_renderDevice.get() || !m_renderDevice->window().target || !m_dataModel || !m_view.get() || m_rendering) {
		return false;
	}

	RBX::Profiling::Mark mark(*m_profiler, true);
	swapBuffers();
	renderOverlay();
	m_renderDevice->beginFrame();
	render(true);
	m_renderDevice->endFrame();
	m_swapPending = true;
	if (m_swapImmediately || !prop_delaySwapBuffer.getValue(&CRenderSettings::singleton()) ||
		!m_dataModel->canDelaySwapBuffer()) {
		swapBuffers();
		m_swapImmediately = false;
	}
	if (m_firstFrame) {
		m_firstFrame = false;
		RBX::Render::Mesh::makeVAR();
		RBX::Render::Mesh::varDirty = true;
	}
	return true;
}

void CRobloxWnd::OnPaint()
{
	m_paintPending = false;
	if (!m_created) {
		return;
	}

	bool painted = false;
	try {
		if (m_graphicsMode == CRenderSettings::c_graphicsModeG3D) {
			painted = paintG3D();
		}
		else {
			painted = paintRbxGfx();
		}
	}
	catch (std::exception& e) {
		RBX::StandardOut::singleton()->print(RBX::MESSAGE_ERROR, e);
	}
	if (!painted && m_dataModel) {
		runViewValid(m_dataModel.get(), this);
	}
	else if (painted) {
		const double now = RBX::getRealTime();
		if (nextPacedFrameTime <= 0.0 || now - nextPacedFrameTime > kTargetFramePeriod * 2.0) {
			nextPacedFrameTime = now + kTargetFramePeriod;
		}
		else {
			nextPacedFrameTime += kTargetFramePeriod;
		}
	}
}

bool CRobloxWnd::isIdleActive() const
{
	return idleWindows.contains(const_cast<CRobloxWnd*>(this)) && m_dataModel && m_host.isShown();
}

bool CRobloxWnd::hasActiveWindow()
{
	return std::any_of(idleWindows.begin(), idleWindows.end(), [](CRobloxWnd* window) {
		return window->isIdleActive();
	});
}

bool CRobloxWnd::renderIdle(double& wait)
{
	std::vector<CRobloxWnd*> windows(idleWindows.begin(), idleWindows.end());
	bool active = false;
	bool rendered = false;
	const double now = RBX::getRealTime();
	const double nextStep = RBX::FrameInterpolator::getNextStepTime();

	for (CRobloxWnd* window : windows) {
		if (!idleWindows.contains(window) || !window->isIdleActive()) {
			continue;
		}

		active = true;
		if (now < nextStep && now >= nextPacedFrameTime) {
			RBX::FrameInterpolator::setExtraFrame(true);
			window->OnPaint();
			RBX::FrameInterpolator::setExtraFrame(false);
			rendered = true;
		}
	}

	wait = 0.0;
	if (active) {
		const double after = RBX::getRealTime();
		if (after >= nextStep) {
			// Physics step is due; brief sub-ms yield instead of 15ms OS timer stall
			wait = 0.0004;
		}
		else {
			double toNextFrame = nextPacedFrameTime - after;
			double toNextStep = nextStep - after;
			if (toNextFrame > 0.0) {
				wait = std::min(toNextFrame, toNextStep);
			}
			else if (!rendered) {
				wait = std::min(0.0004, toNextStep);
			}
		}
	}

	return active;
}

void CRobloxWnd::updateInput()
{
	for (CRobloxWnd* window : idleWindows) {
		if (!window->m_userInput) {
			continue;
		}

		if (window->isIdleActive()) {
			window->m_userInput->setViewport(
				window->viewWidth(), window->viewHeight(), window->m_host.isAtScreenOrigin()
			);
			window->m_userInput->updateCapture();
		}
		else {
			window->m_userInput->releaseMouse();
		}
	}
}

std::string CRobloxWnd::getMetric(const std::string& metric) const
{
	if (metric == "graphicsMode") {
		return RBX::Reflection::EnumDesc<CRenderSettings::GraphicsMode>::singleton().convertToString(m_graphicsMode);
	}

	if (metric == "FRM") {
		if (!m_visualEngine) {
			return "N/A";
		}
		if (!Ogre::frameRateManagerEnabled && m_visualEngine->m_frameRateManager.getFrameCount() < 30) {
			return "Off";
		}

		Ogre::VisualEngine::FrameRateManager::FrameStats& frame = m_visualEngine->getFrameRateManager().getFrame(0);
		int visible = (int) frame.m_visibleCount;
		int rendered = (int) frame.m_renderedCount;
		int value = 0;
		if (visible > 0) {
			value = (int) ((1.0 - (double) rendered / visible) * 100.0);
		}

		int subEntities = 0;
		Ogre::SceneNode* root = m_visualEngine->m_sceneManager->getRootSceneNode();
		for (int i = 0; i < root->numChildren(); i++) {
			Ogre::RbxSceneNode* node = dynamic_cast<Ogre::RbxSceneNode*>(root->getChild(i));
			if (node) {
				if (Ogre::RbxEntity* entity = dynamic_cast<Ogre::RbxEntity*>(node->getAttachedObject(0))) {
					subEntities += entity->getNumSubEntities();
				}
			}
		}

		char buffer[128];
		std::snprintf(buffer, sizeof(buffer), "On  %2d%% r=%d v=%d w=%d", value, rendered, visible, subEntities);
		return buffer;
	}

	if (metric == "Shadows") {
		if (!m_visualEngine) {
			return "?";
		}
		if (!RBX::ViewBase::getShadowsEnabled()) {
			return "Off";
		}
		Ogre::RbxSceneManager* sceneManager = static_cast<Ogre::RbxSceneManager*>(m_visualEngine->m_sceneManager);
		int casters = (int) sceneManager->getShadowCasterList().size();
		return "On  #casters=" + Ogre::StringConverter::toString(casters);
	}

	if (metric == "antiAliasing") {
		if (!m_visualEngine) {
			return "N/A";
		}
		std::string result;
		switch (m_visualEngine->m_antialiasing) {
		case 1:
			result = "On";
			break;
		case 2:
			result = "Off";
			break;
		}
		return result;
	}

	if (metric == "bevels") {
		if (!m_visualEngine) {
			return "N/A";
		}
		return RBX::ViewNew::getBevelsEnabled() ? "On" : "Off";
	}

	if (metric == "videoMemory") {
		return RBX::StringConverter<int>::convertToString(Ogre::getVideoMemorySize(m_video.device()));
	}

	if (metric == "GfxTime") {
		if (!m_visualEngine) {
			return "?";
		}
		float ms;
		if (Ogre::frameRateManagerEnabled) {
			if (m_visualEngine->m_frameRateManager.getFrameCount() == 0) {
				return "??";
			}
			ms = m_visualEngine->getFrameRateManager().getFrame(0).m_frameTime;
		}
		else {
			ms = m_view->getRenderStats().cpuRenderTotal.elapsedTime();
			ms *= 1000.0;
		}
		double fps = ms >= 1.0 ? 1000.0 / ms : 1000.0;

		char buffer[256];
		std::snprintf(buffer, sizeof(buffer), "%.1fms (%.1ffps)", ms, fps);
		return buffer;
	}

	return "";
}

CRobloxWnd::RenderStatsItem::RenderStatsItem(RenderStats* stats, RBX::Platform::Video* video)
{
	m_stats = stats;
	m_video = video;
	createBoundChildItem("2D CPU Render", stats->render2D);

	RBX::Stats::Item* total = createBoundChildItem("3D CPU Total", stats->cpuRenderTotal);
	total->createBoundChildItem("CPU Shadow", stats->cpuShadow);
	total->createBoundChildItem("computeProxyArrays", stats->computeProxyArrays);
	total->createBoundChildItem("Sort", stats->sort);
	total->createBoundChildItem("Proxy count", stats->diffuseProxyCount);

	RBX::Stats::Item* triangles = total->createBoundChildItem("Total Triangles", stats->totalTriangles);
	triangles->createBoundChildItem("Ambient + Unshadowed", stats->unshadowedTriangles);
	triangles->createBoundChildItem("Mark Shadows", stats->markShadowsTriangles);
	triangles->createBoundChildItem("Shadowed Light", stats->shadowedLightTriangles);

	createBoundChildItem("SwapBuffer", stats->swapBuffer);

	m_aggregation = createChildItem("Aggregation");
	m_aggregation->createBoundChildItem("Total Chunks", RenderStats::chunkCount);
	m_aggregation->createBoundChildItem("Aggregated Chunks", RenderStats::aggregatedChunkCount);
	m_aggregation->createBoundChildItem("AggregateChunks", RenderStats::aggregateChunkCount);

	RBX::Stats::Item* memory = createChildItem("Memory");
	m_textureMemory = memory->createChildItem("Tex");
	m_varMemory = memory->createChildItem("VAR");
	m_videoMemory = memory->createChildItem("Video");

	RBX::Stats::Item* stateChanges = createChildItem("State Changes");
	m_majorStateChanges = stateChanges->createChildItem("Major");
	m_minorStateChanges = stateChanges->createChildItem("Minor");
}

void CRobloxWnd::RenderStatsItem::update()
{
	int chunkCount = RenderStats::chunkCount;
	if (chunkCount == 0) {
		m_aggregation->setValue(0.0, "n/a");
	}
	else if (RenderStats::aggregateChunkCount == 0) {
		m_aggregation->formatValue(0.0, "%.0f%%, %.2g", 0.0, 1.0);
	}
	else {
		float total = chunkCount;
		float rendered = RenderStats::aggregateChunkCount - RenderStats::aggregatedChunkCount + chunkCount;
		float ratio = (total - rendered) / (total - 1.0);
		m_aggregation->formatValue(ratio, "%.0f%%, %.2g", ratio * 100.0, total / rendered);
	}

	m_majorStateChanges->formatValue(
		m_stats->majorGLStateChanges, "%d/%d", m_stats->majorGLStateChanges, m_stats->majorStateChanges
	);
	m_minorStateChanges->formatValue(
		m_stats->minorGLStateChanges, "%d/%d", m_stats->minorGLStateChanges, m_stats->minorStateChanges
	);

	m_textureMemory->formatMem(RBX::Render::G3DTexture::sizeOfAllTexturesInMemory());
	m_varMemory->formatMem(RBX::Render::G3DVARArea::sizeOfAllVARAreasInMemory());
	RBX::Gpu::Device* device = m_video->loadedDevice();
	m_videoMemory->formatMem(device ? device->adapter().videoMemory : 0);
}

void CRobloxWnd::setWorkspace(CWorkspace* workspace)
{
	if (workspace != m_workspace) {
		if (m_dataModel) {
			RBX::DataModel::Lock lock(m_dataModel);
			if (m_renderStatsItem) {
				m_renderStatsItem->setParent(nullptr);
				m_renderStatsItem.reset();
			}
			if (RBX::ControllerService* controllers = m_dataModel->find<RBX::ControllerService>()) {
				controllers->setHardwareDevice(nullptr);
			}
			m_swapPending = false;
			m_view.reset();
			removeRunView(m_dataModel.get(), this);
			m_userInput.reset();
		}

		m_workspace = workspace;
		if (workspace) {
			m_dataModel = workspace->dataModel();
		}
		else {
			m_dataModel.reset();
		}

		if (m_dataModel && m_created) {
			m_userInput = std::make_unique<UserInput>(m_inputHost, *m_window, m_dataModel.get());
			m_userInput->setViewport(viewWidth(), viewHeight(), false);
			m_userInput->setFocused(m_host.hasViewportFocus());

			RBX::DataModel::Lock lock(m_dataModel);
			CRenderSettings::singleton().updateQualityProfile(false);
			if (m_graphicsMode == CRenderSettings::c_graphicsModeG3D) {
				createG3DView();
			}
			else {
				createRbxGfxView();
			}
			m_userInput->init(m_adorn.get());
			AdjustThrottle(0.0);
			applyThrottle();

			m_dataModel->create<RBX::ControllerService>()->setHardwareDevice(m_userInput.get());
			RBX::Stats::StatsService* stats = m_dataModel->create<RBX::Stats::StatsService>();

			m_renderStatsItem =
				RBX::Creatable<RBX::Instance>::create<RenderStatsItem>(&m_view->getRenderStats(), &m_video);
			m_renderStatsItem->setName("Render");
			m_renderStatsItem->setParent(stats);
			m_renderStatsItem->createBoundChildItem(*m_profiler);

			m_dataModel->create<RBX::RunService>()->addRunView(this);
		}
	}
	InvalidateRunView();
}

void CRobloxWnd::OnDestroy()
{
	m_created = false;
	idleWindows.erase(this);
	swapBuffers();
	setWorkspace(nullptr);
	if (m_window) {
		destroyGraphics();
	}

	m_host.detach();
	m_window.reset();
}
