#ifndef RBXVIEW_VIEW_H
#define RBXVIEW_VIEW_H

#include "ViewBase.h"
#include "renderlib/AggregatingSceneManager.h"
#include "util/Signals.h"

#include <G3D/ReferenceCount.h>
#include <map>
#include <memory>

namespace RBX {

class DataModel;
class Instance;

namespace Gpu {
class Device;
} // namespace Gpu

namespace Render {
class G3DSky;
class Material;
class Model;
class RenderScene;
class G3DTextureManager;
} // namespace Render

namespace View {

class MaterialFactory;

class View : public ViewBase
{
private:
	std::shared_ptr<Render::G3DSky> sky;
	std::shared_ptr<DataModel> dataModel;
	std::map<Instance*, Render::Model*> models;
	Signals::ScopedConnection lightingChangedConnection;
	Signals::ScopedConnection workspaceDescendentAddedConnection;
	bool lightingValid;

public:
	std::unique_ptr<Render::SceneManager> sceneManager;
	std::unique_ptr<Render::RenderScene> renderLibScene;
	std::unique_ptr<Render::G3DTextureManager> textureManager;
	std::unique_ptr<MaterialFactory> materialFactory;

	View(std::shared_ptr<DataModel> dataModel, Gpu::Device& device);
	~View() override;

	void render(void* rd) override;

	G3D::ReferenceCountedPointer<Render::Material> getMaterial(G3D::ReferenceCountedPointer<Render::Material>);

	float getShadingQuality() const override;
	float getMeshDetail() const override;
	void updateSettings(float shadingQuality, float meshDetail, bool shadows, float cameraDistance) override;
	void suppressSkybox() override;
	Instance* getWorkspace() override;
	RenderStats& getRenderStats() override;

private:
	void onWorkspaceDescendentAdded(std::shared_ptr<Instance> descendent) override;
	void updateLighting() override;
	void invalidateLighting(bool updateSkybox) override;
};

} // namespace View
} // namespace RBX

#endif // RBXVIEW_VIEW_H
