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

#include <QWidget>
#include <atomic>
#include <memory>

class CWorkspace;
class QWindow;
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

class CRobloxWnd : public QWidget, public RBX::IRunView, public RBX::IMetric, private RBX::Platform::Listener
{
public:
	CRobloxWnd(bool alpha, QWidget* parent);
	~CRobloxWnd() override;

	void createRbxGfxView();
	void resizeRbxGfx(int cx, int cy);
	void buildGui();
	void setActive(bool active);
	void createRenderDevice(int width, int height);
	void destroyRenderDevice();
	void takeFocus();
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
	void OnKillFocus();

protected:
	bool eventFilter(QObject* watched, QEvent* event) override;
	void resizeEvent(QResizeEvent* event) override;

private:
	class RenderStatsItem : public RBX::Stats::Item
	{
	public:
		RenderStatsItem(RenderStats* stats);

		void update() override;

	private:
		RBX::Stats::Item* m_aggregation;
		RBX::Stats::Item* m_textureMemory;
		RBX::Stats::Item* m_varMemory;
		RBX::Stats::Item* m_videoMemory;
		RBX::Stats::Item* m_majorStateChanges;
		RBX::Stats::Item* m_minorStateChanges;
		RenderStats* m_stats;
	};

	void onEvent(const RBX::Platform::Event& event) override;
	void onFocusChanged(QWidget* now);
	void raiseViewport();
	void embed();
	bool isIdleActive() const;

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
	std::unique_ptr<RBX::Platform::Window> m_window;
	QWindow* m_foreign;
	QWidget* m_container;
	std::unique_ptr<RBX::Render::G3DRenderDevice> m_renderDevice;
	std::unique_ptr<RBX::ViewBase> m_view;
	std::unique_ptr<RBX::Adorn> m_adorn;
	Ogre::VisualEngine* m_visualEngine;
	std::atomic<bool> m_paintPending;
	bool m_created;
};

#endif // ROBLOXWND_H
