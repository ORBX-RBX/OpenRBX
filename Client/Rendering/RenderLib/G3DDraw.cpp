#include "renderlib/G3DDraw.h"

#include <G3D/CoordinateFrame.h>
#include <G3D/g3dmath.h>
#include <cmath>
#include <vector>

namespace RBX::Render {

const int G3DDraw::SPHERE_SECTIONS = 40;

void G3DDraw::lineSegment(
	const G3D::LineSegment& lineSegment, G3DRenderDevice* renderDevice, const G3D::Color4& color, float scale
)
{
	renderDevice->pushState();

	renderDevice->setShadeMode(G3DRenderDevice::SHADE_SMOOTH);
	renderDevice->setColor(color);

	G3D::Vector3 v0 = lineSegment.point(0);
	G3D::Vector3 v1 = lineSegment.point(1);

	G3D::Vector4 s0 = renderDevice->project(v0);
	G3D::Vector4 s1 = renderDevice->project(v1);

	float L = 2 * scale;
	if ((s0.w > 0) && (s1.w > 0)) {
		L = 15.0f * (s0.w + s1.w) / 2.0f;
	}
	else if (s0.w > 0) {
		L = G3D::max(15 * s0.w, 10.0f);
	}
	else if (s1.w > 0) {
		L = G3D::max(15.0f * s1.w, 10.0f);
	}

	renderDevice->setLineWidth(L);

	G3D::Vector3 eye =
		renderDevice->getObjectToWorldMatrix().pointToObjectSpace(renderDevice->getCameraToWorldMatrix().translation);
	G3D::Vector3 E = eye - v0;
	G3D::Vector3 V = v1 - v0;
	G3D::Vector3 U = E.cross(V);
	G3D::Vector3 N = V.cross(U).direction();

	renderDevice->setDepthTest(G3DRenderDevice::DEPTH_LEQUAL);
	renderDevice->setBlendFunc(G3DRenderDevice::BLEND_SRC_ALPHA, G3DRenderDevice::BLEND_ONE_MINUS_SRC_ALPHA);

	renderDevice->beginPrimitive(G3DRenderDevice::LINES);
	renderDevice->setNormal(N);
	renderDevice->sendVertex(v0);
	renderDevice->sendVertex(v1);
	renderDevice->endPrimitive();
	renderDevice->popState();
}

void G3DDraw::ray(const G3D::Ray& ray, G3DRenderDevice* renderDevice, const G3D::Color4& color, float scale)
{
	G3D::Vector3 tip = ray.origin + ray.direction;
	G3D::Vector3 u = ray.direction.direction();
	G3D::Vector3 v;
	if (u.x == 0) {
		v = G3D::Vector3::unitX();
	}
	else {
		v = G3D::Vector3::unitY();
	}
	G3D::Vector3 w = u.cross(v).direction();
	v = w.cross(u).direction();
	G3D::Vector3 back = tip - u * 0.3f * scale;

	G3DRenderDevice::ShadeMode oldShadeMode = renderDevice->shadeMode();
	G3D::Color4 oldColor = renderDevice->color();

	renderDevice->setShadeMode(G3DRenderDevice::SHADE_SMOOTH);
	renderDevice->setColor(color);

	auto raw = [&](const G3D::Vector3& normal, const G3D::Vector3& position) {
		G3DRenderDevice::Vertex vertex = renderDevice->vertex(G3D::Vector4(position, 1));
		vertex.normal = normal;
		return vertex;
	};

	float r = scale * .1f;
	renderDevice->beginPrimitive(G3DRenderDevice::TRIANGLES);
	renderDevice->setNormal(u);
	for (int a = 0; a < SPHERE_SECTIONS; ++a) {
		float angle0 = a * (float) G3D_PI * 2.0f / SPHERE_SECTIONS;
		float angle1 = (a + 1) * (float) G3D_PI * 2.0f / SPHERE_SECTIONS;
		G3D::Vector3 dir0(cos(angle0) * v + sin(angle0) * w);
		G3D::Vector3 dir1(cos(angle1) * v + sin(angle1) * w);

		renderDevice->primitiveVertices.push_back(raw(dir0, tip));
		renderDevice->primitiveVertices.push_back(raw(dir0, back + dir0 * r));
		renderDevice->primitiveVertices.push_back(raw(dir1, back + dir1 * r));
	}
	renderDevice->endPrimitive();
	renderDevice->minGLStateChange(SPHERE_SECTIONS * 5);

	std::vector<G3DRenderDevice::Vertex> fan;
	for (int a = 0; a <= SPHERE_SECTIONS; ++a) {
		float angle = a * (float) G3D_PI * 2.0f / SPHERE_SECTIONS;
		G3D::Vector3 dir = sin(angle) * v + cos(angle) * w;
		fan.push_back(raw(-u, back + dir * r));
	}
	renderDevice->sendPrimitive(G3DRenderDevice::TRIANGLE_FAN, fan);
	renderDevice->minGLStateChange(SPHERE_SECTIONS);

	renderDevice->setColor(oldColor);
	renderDevice->setShadeMode(oldShadeMode);
	lineSegment(G3D::LineSegment::fromTwoPoints(ray.origin, back), renderDevice, color, scale);
}

void G3DDraw::axes(
	G3DRenderDevice* renderDevice,
	const G3D::Color4& xColor,
	const G3D::Color4& yColor,
	const G3D::Color4& zColor,
	float scale
)
{
	G3D::CoordinateFrame cframe;

	G3D::Vector3 c = cframe.translation;
	G3D::Vector3 x = cframe.rotation.getColumn(0).direction() * 2 * scale;
	G3D::Vector3 y = cframe.rotation.getColumn(1).direction() * 2 * scale;
	G3D::Vector3 z = cframe.rotation.getColumn(2).direction() * 2 * scale;

	ray(G3D::Ray::fromOriginAndDirection(c, x), renderDevice, xColor, scale);
	ray(G3D::Ray::fromOriginAndDirection(c, y), renderDevice, yColor, scale);
	ray(G3D::Ray::fromOriginAndDirection(c, z), renderDevice, zColor, scale);

	const float xx = -3;
	const float yy = xx * 1.4f;

	G3D::Vector4 xc2D = renderDevice->project(c + x * 1.1f);
	G3D::Vector4 yc2D = renderDevice->project(c + y * 1.1f);
	G3D::Vector4 zc2D = renderDevice->project(c + z * 1.1f);

	G3D::Vector2 x2D = (xc2D.w > 0) ? xc2D.xy() : G3D::Vector2(-2000, -2000);
	G3D::Vector2 y2D = (yc2D.w > 0) ? yc2D.xy() : G3D::Vector2(-2000, -2000);
	G3D::Vector2 z2D = (zc2D.w > 0) ? zc2D.xy() : G3D::Vector2(-2000, -2000);

	float xS = (xc2D.w > 0) ? G3D::clamp(10 * xc2D.w * scale, .1f, 5) : 0;
	float yS = (yc2D.w > 0) ? G3D::clamp(10 * yc2D.w * scale, .1f, 5) : 0;
	float zS = (zc2D.w > 0) ? G3D::clamp(10 * zc2D.w * scale, .1f, 5) : 0;

	renderDevice->push2D();
	renderDevice->setBlendFunc(G3DRenderDevice::BLEND_SRC_ALPHA, G3DRenderDevice::BLEND_ONE_MINUS_SRC_ALPHA);
	renderDevice->setLineWidth(2);

	renderDevice->beginPrimitive(G3DRenderDevice::LINES);
	renderDevice->setColor(xColor * 0.8f);
	renderDevice->sendVertex(G3D::Vector2(-xx, yy) * xS + x2D);
	renderDevice->sendVertex(G3D::Vector2(xx, -yy) * xS + x2D);
	renderDevice->sendVertex(G3D::Vector2(xx, yy) * xS + x2D);
	renderDevice->sendVertex(G3D::Vector2(-xx, -yy) * xS + x2D);

	renderDevice->setColor(yColor * 0.8f);
	renderDevice->sendVertex(G3D::Vector2(-xx, yy) * yS + y2D);
	renderDevice->sendVertex(G3D::Vector2(0, 0) * yS + y2D);
	renderDevice->sendVertex(G3D::Vector2(0, 0) * yS + y2D);
	renderDevice->sendVertex(G3D::Vector2(0, -yy) * yS + y2D);
	renderDevice->sendVertex(G3D::Vector2(xx, yy) * yS + y2D);
	renderDevice->sendVertex(G3D::Vector2(0, 0) * yS + y2D);
	renderDevice->endPrimitive();

	renderDevice->beginPrimitive(G3DRenderDevice::LINE_STRIP);
	renderDevice->setColor(zColor * 0.8f);
	renderDevice->sendVertex(G3D::Vector2(xx, yy) * zS + z2D);
	renderDevice->sendVertex(G3D::Vector2(-xx, yy) * zS + z2D);
	renderDevice->sendVertex(G3D::Vector2(xx, -yy) * zS + z2D);
	renderDevice->sendVertex(G3D::Vector2(-xx, -yy) * zS + z2D);
	renderDevice->endPrimitive();
	renderDevice->pop2D();
}

void G3DDraw::rect2D(const G3D::Rect2D& rect, G3DRenderDevice* renderDevice, const G3D::Color4& color)
{
	const G3D::Rect2D texCoord = G3D::Rect2D::xywh(0, 0, 1, 1);
	const G3D::Rect2D* tx[4] = {&texCoord, &texCoord, &texCoord, &texCoord};

	int N = G3D::iMin(4, (int) renderDevice->numTextureCoords());

	renderDevice->pushState();
	renderDevice->setColor(color);
	renderDevice->beginPrimitive(G3DRenderDevice::QUADS);
	for (int i = 0; i < 4; ++i) {
		for (int t = 0; t < N; ++t) {
			renderDevice->setTexCoord(t, tx[t]->corner(i));
		}
		renderDevice->sendVertex(rect.corner(i));
	}
	renderDevice->endPrimitive();
	renderDevice->popState();
}

} // namespace RBX::Render
