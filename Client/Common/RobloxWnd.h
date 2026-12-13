#ifndef ROBLOXWND_H
#define ROBLOXWND_H

#include "RenderSettings.h"
#include "UserInput.h"
#include "ViewBase.h"
#include "platform/Window.h"
#include "rbxgraphics/Adorn.h"
#include "util/IMetric.h"
#include "util/Profiling.h"
#include "util/RunStateOwner.h"
#include "v8datamodel/Stats.h"

#include <atomic>
#include <functional>
#include <memory>
#include <string>

class CWorkspace;
class RenderStats;

namespace Ogre {
class VisualEngine;
}

namespace RBX {
class DataModel;

namespace Render {
class G3DRenderDevice;
}
} // namespace RBX

class CRobloxWnd : public RBX::IRunView, public RBX::IMetric, private RBX::Platform::Listener
{
public:
	class Host
	{
	public:
		virtual void attach(RBX::Platform::Window& window) = 0;
		virtual void detach() = 0;
		virtual void post(std::function<void()> function) = 0;
		virtual bool isShown() const = 0;
		virtual bool isAtScreenOrigin() const = 0;
		virtual bool hasViewportFocus() const = 0;
		virtual void takeFocus() = 0;
		virtual void focusChanged(bool focused) = 0;
		virtual void requestClose() = 0;
		virtual void warning(const std::string& title, const std::string& text) = 0;
		virtual void quit() = 0;
		virtual bool preTranslateEvent(const RBX::Platform::Event& event) = 0;

	protected:
		~Host() = default;
	};

	class Overlay
	{
	public:
		virtual void render(RBX::Adorn* adorn) = 0;

	protected:
		~Overlay() = default;
	};

	CRobloxWnd(bool alpha, Host& host, RBX::Platform::Video& video, UserInput::Host& inputHost);
	~CRobloxWnd() override;

	RBX::Platform::Window* window() const { return m_window.get(); }
	int viewWidth() const;
	int viewHeight() const;
	void setInsets(int right, int bottom);
	void setOverlay(Overlay* overlay);

	void createRbxGfxView();
	void resizeRbxGfx(int cx, int cy);
	void buildGui();
	void setActive(bool active);
	void createRenderDevice(int width, int height);
	void destroyRenderDevice();
	void destroyGraphics();
	void swapBuffers();
	void applyThrottle();
	void createRbxGfx(int cx, int cy);
	void createG3D(int width, int height);
	void resizeG3D(int cx, int cy);
	void createG3DView();
	void renderG3D(bool draw2d);
	void renderRbxGfx(bool draw2d);
	void render(bool draw2d);
	bool paintRbxGfx();
	bool paintG3D();
	void setWorkspace(CWorkspace* workspace);

	void InvalidateRunView() override;
	void AdjustThrottle(double frameRate) override;

	static bool hasActiveWindow();
	static bool renderIdle(double& wait);
	static void updateInput();

	std::string getMetric(const std::string& metric) const override;

	bool create();
	void OnDestroy();
	void OnTimer();
	void OnSize(int cx, int cy);
	void OnPaint();
	void OnSetFocus();
	void raiseViewport();
	void OnKillFocus();

private:
	class RenderStatsItem : public RBX::Stats::Item
	{
	public:
		RenderStatsItem(RenderStats* stats, RBX::Platform::Video* video);

		void update() override;

	private:
		RBX::Stats::Item* m_aggregation;
		RBX::Stats::Item* m_textureMemory;
		RBX::Stats::Item* m_varMemory;
		RBX::Stats::Item* m_videoMemory;
		RBX::Stats::Item* m_majorStateChanges;
		RBX::Stats::Item* m_minorStateChanges;
		RenderStats* m_stats;
		RBX::Platform::Video* m_video;
	};

	void onEvent(const RBX::Platform::Event& event) override;
	bool isIdleActive() const;
	void updateOverlay();
	void destroyOverlay();
	void renderOverlay();

	CRenderSettings::GraphicsMode m_graphicsMode;
	int m_fallbackCount;
	std::shared_ptr<RenderStatsItem> m_renderStatsItem;
	CWorkspace* m_workspace;
	std::shared_ptr<RBX::DataModel> m_dataModel;
	bool m_firstFrame;
	std::unique_ptr<UserInput> m_userInput;
	bool m_alpha;
	bool m_rendering;
	bool m_swapPending;
	bool m_swapImmediately;
	double m_throttle;
	std::unique_ptr<RBX::Profiling::CodeProfiler> m_profiler;
	Host& m_host;
	RBX::Platform::Video& m_video;
	UserInput::Host& m_inputHost;
	std::unique_ptr<RBX::Platform::Window> m_window;
	std::unique_ptr<RBX::Render::G3DRenderDevice> m_renderDevice;
	std::unique_ptr<RBX::ViewBase> m_view;
	std::unique_ptr<RBX::Adorn> m_adorn;
	Ogre::VisualEngine* m_visualEngine;
	Overlay* m_overlay;
	std::unique_ptr<RBX::Render::G3DRenderDevice> m_overlayDevice;
	std::unique_ptr<RBX::Adorn> m_overlayAdorn;
	int m_insetRight;
	int m_insetBottom;
	std::atomic<bool> m_paintPending;
	bool m_created;
};

#endif // ROBLOXWND_H
