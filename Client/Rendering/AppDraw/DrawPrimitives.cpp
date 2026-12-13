#include "appdraw/DrawPrimitives.h"

#include "renderlib/G3DDraw.h"
#include "renderlib/G3DRenderDevice.h"
#include "util/IndexBox.h"
#include "util/Rect.h"

#include <G3D/Rect2D.h>
#include <cmath>
#include <numbers>
#include <vector>

namespace RBX {

void DrawPrimitives::rawSphere(float radius, Render::G3DRenderDevice* rd)
{
	using Vertex = Render::G3DRenderDevice::Vertex;

	const int slices = 15;
	const int stacks = 15;
	float sinCache1a[slices + 1];
	float cosCache1a[slices + 1];
	float sinCache1b[stacks + 1];
	float cosCache1b[stacks + 1];
	float sinCache2b[stacks + 1];
	float cosCache2b[stacks + 1];
	std::vector<Vertex> vertices;

	auto normal = [&](float x, float y, float z) { rd->glNormal = G3D::Vector3(x, y, z); };
	auto vertex = [&](float x, float y, float z) { vertices.push_back(rd->vertex(G3D::Vector4(x, y, z, 1))); };
	auto end = [&](Render::G3DRenderDevice::Primitive primitive) {
		rd->sendPrimitive(primitive, vertices);
		vertices.clear();
	};

	for (int i = 0; i < slices; i++) {
		float angle = 2 * std::numbers::pi * i / slices;
		sinCache1a[i] = std::sin((double) angle);
		cosCache1a[i] = std::cos((double) angle);
	}

	for (int j = 0; j <= stacks; j++) {
		float angle = std::numbers::pi * j / stacks;
		sinCache2b[j] = std::sin((double) angle);
		cosCache2b[j] = std::cos((double) angle);
		sinCache1b[j] = radius * std::sin((double) angle);
		cosCache1b[j] = radius * std::cos((double) angle);
	}

	sinCache1b[0] = 0;
	sinCache1b[stacks] = 0;

	sinCache1a[slices] = sinCache1a[0];
	cosCache1a[slices] = cosCache1a[0];

	float sintemp2 = sinCache1b[1];
	float zHigh = cosCache1b[1];
	float sintemp3 = sinCache2b[1];
	float costemp3 = cosCache2b[1];
	normal(sinCache1a[0] * sinCache2b[0], cosCache1a[0] * sinCache2b[0], cosCache2b[0]);

	vertex(0.0f, 0.0f, radius);

	for (int i = slices; i >= 0; i--) {
		normal(sinCache1a[i] * sintemp3, cosCache1a[i] * sintemp3, costemp3);
		vertex(sintemp2 * sinCache1a[i], sintemp2 * cosCache1a[i], zHigh);
	}

	end(Render::G3DRenderDevice::TRIANGLE_FAN);

	sintemp2 = sinCache1b[stacks - 1];
	zHigh = cosCache1b[stacks - 1];
	sintemp3 = sinCache2b[stacks - 1];
	costemp3 = cosCache2b[stacks - 1];
	normal(sinCache1a[stacks] * sinCache2b[stacks], cosCache1a[stacks] * sinCache2b[stacks], cosCache2b[stacks]);

	vertex(0.0f, 0.0f, -radius);

	for (int i = 0; i <= slices; i++) {
		normal(sinCache1a[i] * sintemp3, cosCache1a[i] * sintemp3, costemp3);
		vertex(sintemp2 * sinCache1a[i], sintemp2 * cosCache1a[i], zHigh);
	}

	end(Render::G3DRenderDevice::TRIANGLE_FAN);

	for (int j = 1; j < stacks - 1; j++) {
		float zLow = cosCache1b[j];
		zHigh = cosCache1b[j + 1];
		float sintemp1 = sinCache1b[j];
		sintemp2 = sinCache1b[j + 1];
		sintemp3 = sinCache2b[j + 1];
		costemp3 = cosCache2b[j + 1];
		float sintemp4 = sinCache2b[j];
		float costemp4 = cosCache2b[j];

		for (int i = 0; i <= slices; i++) {
			normal(sinCache1a[i] * sintemp3, cosCache1a[i] * sintemp3, costemp3);
			vertex(sintemp2 * sinCache1a[i], sintemp2 * cosCache1a[i], zHigh);
			normal(sinCache1a[i] * sintemp4, cosCache1a[i] * sintemp4, costemp4);
			vertex(sintemp1 * sinCache1a[i], sintemp1 * cosCache1a[i], zLow);
		}

		end(Render::G3DRenderDevice::QUAD_STRIP);
	}
}

void DrawPrimitives::rawCylinderAlongX(float radius, float axis, Render::G3DRenderDevice* rd)
{
	using Vertex = Render::G3DRenderDevice::Vertex;

	const int slices = 12;
	float sinCache[slices + 1];
	float cosCache[slices + 1];
	std::vector<Vertex> vertices;

	auto end = [&](Render::G3DRenderDevice::Primitive primitive) {
		rd->sendPrimitive(primitive, vertices);
		vertices.clear();
	};

	for (int i = 0; i < slices; i++) {
		float angle = 2 * std::numbers::pi * i / slices;
		sinCache[i] = std::sin((double) angle);
		cosCache[i] = std::cos((double) angle);
	}

	sinCache[slices] = sinCache[0];
	cosCache[slices] = cosCache[0];

	float translation = -axis * 0.5;
	float zNormal = 0.0f / std::fabs(axis);
	float xyNormalRatio = axis / std::fabs(axis);

	for (int i = 0; i <= slices; i++) {
		G3D::Vector3 normal(zNormal, xyNormalRatio * cosCache[i], -(xyNormalRatio * sinCache[i]));
		Vertex low = rd->vertex(G3D::Vector4(translation, radius * cosCache[i], -(radius * sinCache[i]), 1));
		Vertex high = rd->vertex(G3D::Vector4(axis + translation, radius * cosCache[i], -(radius * sinCache[i]), 1));
		low.normal = normal;
		high.normal = normal;
		vertices.push_back(low);
		vertices.push_back(high);
	}

	end(Render::G3DRenderDevice::QUAD_STRIP);

	auto disk = [&](float x, float side) {
		rd->glNormal = G3D::Vector3(0, 0, 1);

		G3D::Vector3 normal(side, 0, 0);
		Vertex center = rd->vertex(G3D::Vector4(x, 0.0f, 0.0f, 1));
		center.normal = normal;
		vertices.push_back(center);

		for (int i = slices; i >= 0; i--) {
			Vertex rim = rd->vertex(G3D::Vector4(x, radius * cosCache[i], -side * (radius * sinCache[i]), 1));
			rim.normal = normal;
			vertices.push_back(rim);
		}

		end(Render::G3DRenderDevice::TRIANGLE_FAN);
	};

	disk(translation + axis, 1.0f);
	disk(translation, -1.0f);
}

void DrawPrimitives::rawBox(const G3D::AABox& box, Render::G3DRenderDevice* rd)
{
	IndexBox indexBox(box.low(), box.high());

	G3D::Vector3 v0, v1, v2, v3;
	rd->beginPrimitive(Render::G3DRenderDevice::QUADS);

	for (int f = 0; f < 6; ++f) {
		indexBox.getFaceCorners(f, v0, v1, v2, v3);
		rd->setNormal(indexBox.getFaceNormal(f));
		rd->sendVertex(v0);
		rd->sendVertex(v1);
		rd->sendVertex(v2);
		rd->sendVertex(v3);
	}

	rd->endPrimitive();
}

void DrawPrimitives::outlineRect2d(const Rect& rect, float thick, Render::G3DRenderDevice* rd, const G3D::Color4& color)
{
	float l = rect.low.x, t = rect.low.y, r = rect.high.x, b = rect.high.y;

	rd->setColor(color);

	rd->setLineWidth(thick);

	rd->setNormal(G3D::Vector3(0, 0, 1));

	rd->beginPrimitive(Render::G3DRenderDevice::LINES);
	rd->sendVertex(G3D::Vector2(l, t));
	rd->sendVertex(G3D::Vector2(r, t));
	rd->sendVertex(G3D::Vector2(r, t));
	rd->sendVertex(G3D::Vector2(r, b));
	rd->sendVertex(G3D::Vector2(r, b));
	rd->sendVertex(G3D::Vector2(l, b));
	rd->sendVertex(G3D::Vector2(l, b));
	rd->sendVertex(G3D::Vector2(l, t));
	rd->endPrimitive();
}

void DrawPrimitives::line2d(
	const G3D::Vector2& p0, const G3D::Vector2& p1, Render::G3DRenderDevice* rd, const G3D::Color4& color
)
{
	rd->setColor(color);

	rd->setLineWidth(1);

	rd->beginPrimitive(Render::G3DRenderDevice::LINES);

	rd->setNormal(G3D::Vector3(0, 0, 1));
	rd->sendVertex(p0);
	rd->sendVertex(p1);
	rd->endPrimitive();
}

void DrawPrimitives::rect2d(const Rect& rect, Render::G3DRenderDevice* rd, const G3D::Color4& color)
{
	rd->setBlendFunc(Render::G3DRenderDevice::BLEND_SRC_ALPHA, Render::G3DRenderDevice::BLEND_ONE_MINUS_SRC_ALPHA);

	Render::G3DDraw::rect2D(G3D::Rect2D::xyxy(rect.low, rect.high), rd, color);

	rd->setBlendFunc(Render::G3DRenderDevice::BLEND_ONE, Render::G3DRenderDevice::BLEND_ZERO);
}

} // namespace RBX
