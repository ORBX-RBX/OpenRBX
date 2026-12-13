#ifndef RENDERLIBNEW_OGRERENDERWINDOW_H
#define RENDERLIBNEW_OGRERENDERWINDOW_H

#include "gpu/Device.h"

#include <OgreRenderWindow.h>

namespace RBX::Render {

class OgreRenderSystem;

class OgreRenderWindow : public Ogre::RenderWindow
{
public:
	explicit OgreRenderWindow(OgreRenderSystem& renderSystem);
	~OgreRenderWindow() override;

	void create(
		const Ogre::String& name,
		unsigned int width,
		unsigned int height,
		bool fullScreen,
		const Ogre::NameValuePairList* miscParams
	) override;
	void destroy() override;
	bool isClosed() const override { return closed; }
	void reposition(int left, int top) override;
	void resize(unsigned int width, unsigned int height) override;
	void windowMovedOrResized() override;
	void swapBuffers(bool waitForVSync = true) override;
	void writeContentsToFile(const Ogre::String& filename) override;
	bool requiresTextureFlipping() const override { return false; }

	Gpu::Target getTarget() const { return target; }
	uint32_t getSamples() const { return samples; }

private:
	void createTarget();

	OgreRenderSystem& renderSystem;
	Gpu::Swapchain swapchain;
	Gpu::Target target;
	uint32_t samples = 1;
	unsigned int requestedWidth = 0;
	unsigned int requestedHeight = 0;
	bool closed = false;
};

} // namespace RBX::Render

#endif // RENDERLIBNEW_OGRERENDERWINDOW_H
