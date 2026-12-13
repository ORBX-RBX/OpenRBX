#include "FileMesh.h"

#include "util/ContentProvider.h"

#include <cstdio>
#include <vector>

namespace RBX::ViewNew {

bool FileMesh::loadFromMeshFile(const G3D::Vector3& scale, const MeshId meshFile)
{
	try {
		std::string filename;
		if (!ContentProvider::singleton().requestContentFile(meshFile, filename)) {
			return false;
		}

		LevelRef level = new Level(Render::G3DRenderDevice::TRIANGLES);
		levels.append(level);

		std::vector<unsigned int> verts;

		FILE* f = fopen(filename.c_str(), "r");
		if (f == nullptr) {
			return false;
		}

		fscanf(f, "version 1.00\n");
		int num_faces;
		if (fscanf(f, "%d\n", &num_faces) != 1) {
			fclose(f);
			return false;
		}

		for (int i = 0; i < num_faces; i++) {
			for (int v = 0; v < 3; v++) {
				float vx, vy, vz;
				float nx, ny, nz;
				float tu, tv, tw;
				if (fscanf(f, "[%f,%f,%f][%f,%f,%f][%f,%f,%f]", &vx, &vy, &vz, &nx, &ny, &nz, &tu, &tv, &tw) != 9) {
					for (unsigned int index : verts) {
						freeVertex(index);
					}
					fclose(f);
					return false;
				}

				G3D::Vector3 vertex(vx * 0.5, vy * 0.5, vz * 0.5);

				verts.push_back(allocVertex(scale * vertex, G3D::Vector3(nx, ny, nz), G3D::Vector2(tu, 1 - tv), true));
			}

			level->indexArray.append(allocVertex(verts[0], 1), allocVertex(verts[1], 1), allocVertex(verts[2], 1));

			for (int j = 0; j < 3; j++) {
				freeVertex(verts[j]);
			}
			verts.clear();
		}

		fclose(f);
	}
	catch (...) {
		return false;
	}

	return true;
}

G3D::ReferenceCountedPointer<RenderNew::Mesh> FileMesh::create(const G3D::Vector3& scale, const MeshId meshFile)
{
	FileMesh* mesh = new FileMesh();
	G3D::ReferenceCountedPointer<RenderNew::Mesh> result = mesh;

	if (!mesh->loadFromMeshFile(scale, meshFile)) {
		return nullptr;
	}

	return result;
}

} // namespace RBX::ViewNew
