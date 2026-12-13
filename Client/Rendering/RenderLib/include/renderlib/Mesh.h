#ifndef RENDERLIB_MESH_H
#define RENDERLIB_MESH_H

#include "renderlib/G3DRenderDevice.h"
#include "renderlib/G3DVAR.h"

#include <G3D/Array.h>
#include <G3D/CoordinateFrame.h>
#include <G3D/MeshAlg.h>
#include <G3D/ReferenceCount.h>
#include <G3D/Vector2.h>
#include <G3D/Vector3.h>
#include <vector>

class CRobloxWnd;
class RobloxWindow;
class ThumbnailGenerator;

namespace RBX::Render {

class Chunk;

class Mesh : public G3D::ReferenceCountedObject
{
public:
	using IndexType = unsigned int;
	using VertexList = G3D::Array<int>;

	class Level : public G3D::ReferenceCountedObject
	{
	public:
		G3D::Array<IndexType> indexArray;
		G3DRenderDevice::Primitive primitive;

		Level();

		Level(G3DRenderDevice::Primitive primitive) : primitive(primitive) {}

		~Level() override;
	};

	using LevelRef = G3D::ReferenceCountedPointer<Level>;

	class ShadowSurface
	{
	public:
		G3D::Array<G3D::MeshAlg::Edge> edgeArray;
		G3D::Array<G3D::Vector3> faceNormalArray;
		G3D::Array<G3D::MeshAlg::Face> faceArray;
		G3D::Array<G3D::Vector3> geometry;
		LevelRef dropShadowGeometry;
	};
	static void setShadowVertex(const G3D::Vector3&);

private:
	friend class ::CRobloxWnd;
	friend class ::RobloxWindow;
	friend class ::ThumbnailGenerator;

	static G3D::MeshAlg::Geometry visibleGeometry;
	static G3D::Array<G3D::Vector2> texCoordArray;
	static G3D::Array<G3D::Vector3> tangentArray;
	static VertexList vertexRefCounts;
	static VertexList freeList;
	static G3DVAR vertexVAR;
	static G3DVAR normalVAR;
	static G3DVAR texCoordVAR;
	static G3DVAR tangentVAR;
	static bool varDirty;

	static void makeVAR();

	static void computeAABounds(
		const std::vector<G3D::ReferenceCountedPointer<Chunk>>& chunkArray, G3D::Vector3& lo, G3D::Vector3& hi
	);

	static G3D::Vector3 findScale;
	static VertexList findGrid[32][32][32];
	static G3D::Array<int>& getFindGridCell(const G3D::Vector3&);
	static unsigned int findVertex(
		const G3D::Array<int>&, const G3D::Vector3&, const G3D::Vector3&, const G3D::Vector2&
	);
	static void toFindGridCoords(const G3D::Vector3&, int&, int&, int&);

protected:
	static void initStatics();

	Mesh();

	void computeShadowSurface(const LevelRef& level);

	G3D::Array<LevelRef> levels;

	int detailIndex(double detail) const { return G3D::iClamp((int) detail, 0, levels.size() - 1); }

	ShadowSurface shadowSurface;

public:
	static G3D::ReferenceCountedPointer<Mesh> aggregate(
		const std::vector<G3D::ReferenceCountedPointer<Chunk>>& chunkArray,
		G3D::CoordinateFrame& outCFrame,
		float& outBoundingRadius
	);
	static unsigned int findVertex(const G3D::Vector3&, const G3D::Vector3&, const G3D::Vector2&);

	~Mesh() override;

	float debugBoundingRadius;

	static void freeVertex(unsigned int index);

	static unsigned int allocVertex(unsigned int i, unsigned int count);

	static unsigned int allocVertex(
		const G3D::Vector3& vertex, const G3D::Vector3& normal, const G3D::Vector2& tex, bool share
	);

	static void beginRender(G3DRenderDevice* rd, bool usetexCoords, bool useTangent);

	static void sendGeometry(const Level* lvl, G3DRenderDevice* rd);

	LevelRef dropShadowMesh() { return shadowSurface.dropShadowGeometry; }

	static void endRender(G3DRenderDevice* rd);

	const LevelRef detailLevel(float detail) const;

	void computeDirectionalShadowVolume(
		const G3D::CoordinateFrame& cframe,
		const G3D::Vector3& wsLightVector,
		G3D::Array<unsigned int>& indexArray,
		G3D::Array<G3D::Vector3>& shadowVertex,
		bool generateLightCap
	) const;

	static void flushVAR();
};

} // namespace RBX::Render

#endif // RENDERLIB_MESH_H
