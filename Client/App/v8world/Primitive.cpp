#include "v8world/Primitive.h"

#include "util/Face.h"
#include "util/Velocity.h"
#include "v8kernel/Body.h"
#include "v8kernel/Constants.h"
#include "v8world/Anchor.h"
#include "v8world/Assembly2.h"
#include "v8world/Ball.h"
#include "v8world/Block.h"
#include "v8world/Contact.h"
#include "v8world/Controller.h"
#include "v8world/Geometry.h"
#include "v8world/IMoving.h"
#include "v8world/Joint.h"
#include "v8world/RigidJoint.h"
#include "v8world/World.h"

#include <atomic>
#include <cmath>
#include <cstddef>

namespace RBX {

bool Primitive::disableSleep = false;

void Primitive::setSizeMultiplier(unsigned int value)
{
	if (value != sizeMultiplier && world == nullptr) {
		sizeMultiplier = value;
	}
}

void Primitive::setPreferredRoot(bool value)
{
	preferredRoot = value;
}

void Primitive::setCustomMass(float mass)
{
	customMass = mass > 0.0f ? mass : 0.0f;

	float effectiveMass = customMass > 0.0f ? customMass : geometry->getGridVolume();
	if (effectiveMass <= 0.0f) {
		effectiveMass = 1.0e-4f;
	}

	body->setMass(effectiveMass);
	body->setMoment(geometry->getMoment(effectiveMass));
}

const Guid& Primitive::getGuid() const
{
	return guid;
}

void Primitive::setGuid(const Guid& value)
{
	guid.copyDataFrom(value);
	guidSetExternally = true;
}

Primitive* Primitive::downstreamPrimitive(Joint* j)
{
	Primitive* answer = j->getPrimitive(0);
	Primitive* other = j->getPrimitive(1);

	if (other != nullptr && answer->clumpDepth <= other->clumpDepth) {
		answer = other;
	}

	return answer;
}

void EdgeList::insertEdge(Primitive* primitive, Edge* edge, EdgeList& list)
{
	Edge* first = list.first;

	edge->setNext(primitive, first);
	edge->setPrev(primitive, nullptr);

	if (first != nullptr) {
		first->setPrev(primitive, edge);
	}

	list.first = edge;
	list.num++;
}

void EdgeList::removeEdge(Primitive* p, Edge* e, EdgeList& list)
{
	Edge* previous = e->getPrev(p);
	Edge* next = e->getNext(p);

	if (previous == nullptr) {
		list.first = next;
	}
	else {
		previous->setNext(p, next);
	}

	if (next != nullptr) {
		next->setPrev(p, previous);
	}

	list.num--;
}

void Primitive::insertEdge(Edge* e)
{
	static const long long jointListOrder = 1LL << 62;
	static std::atomic<long long> numInserted(0);

	Primitive* prim0 = e->getPrimitive(0);
	Primitive* prim1 = e->getPrimitive(1);

	long long listOrder = numInserted.fetch_add(1, std::memory_order_relaxed);

	if (e->getEdgeType() == Edge::JOINT) {
		e->setListOrder(jointListOrder + listOrder);

		Assembly::onTreeChanged();

		EdgeList::insertEdge(prim0, e, e->getPrimitive(0)->joints);

		if (prim1 != nullptr) {
			EdgeList::insertEdge(prim1, e, e->getPrimitive(1)->joints);
		}
	}
	else {
		e->setListOrder(listOrder);

		EdgeList::insertEdge(prim0, e, e->getPrimitive(0)->contacts);
		EdgeList::insertEdge(prim1, e, e->getPrimitive(1)->contacts);

		prim0->world->contactPairs.insert(prim0, prim1, static_cast<Contact*>(e));
	}
}

void Primitive::removeEdge(Edge* e)
{
	Primitive* prim0 = e->getPrimitive(0);
	Primitive* prim1 = e->getPrimitive(1);

	if (e->getEdgeType() == Edge::JOINT) {
		Assembly::onTreeChanged();

		EdgeList::removeEdge(prim0, e, e->getPrimitive(0)->joints);

		if (prim1 != nullptr) {
			EdgeList::removeEdge(prim1, e, e->getPrimitive(1)->joints);
		}
	}
	else {
		EdgeList::removeEdge(prim0, e, e->getPrimitive(0)->contacts);
		EdgeList::removeEdge(prim1, e, e->getPrimitive(1)->contacts);

		prim0->world->contactPairs.erase(prim0, prim1);
	}
}

Edge* Primitive::getFirstEdge() const
{
	Edge* edge = joints.first;

	if (edge == nullptr) {
		edge = contacts.first;
	}

	return edge;
}

Edge* Primitive::getNextEdge(Edge* e) const
{
	Edge* next = e->getNext(this);

	if (next != nullptr) {
		return next;
	}

	if (e->getEdgeType() == Edge::JOINT) {
		return contacts.first;
	}

	return nullptr;
}

void Primitive::onNewTouch(Primitive* p0, Primitive* p1)
{
	Clump* clump0 = p0->clump;
	Clump* clump1 = p1->clump;

	if (p0->myOwner->reportTouches()) {
		if (clump0->getSleepStatus() == Sim::AWAKE || clump1->getSleepStatus() == Sim::AWAKE) {
			p0->world->onPrimitiveTouched(p0, p1);
		}
	}

	clump0 = p1->clump;
	clump1 = p0->clump;

	if (p1->myOwner->reportTouches()) {
		if (clump0->getSleepStatus() == Sim::AWAKE || clump1->getSleepStatus() == Sim::AWAKE) {
			p1->world->onPrimitiveTouched(p1, p0);
		}
	}
}

void Primitive::setClump(Clump* set)
{
	if (set != clump) {
		if (clump != nullptr) {
			clump->removePrimitive(this);
		}

		clump = set;

		if (set != nullptr) {
			set->insertPrimitive(this);
		}

		Assembly::onTreeChanged();
	}
}

Assembly* Primitive::getAssembly() const
{
	if (clump != nullptr) {
		return clump->getRootAssembly();
	}

	return nullptr;
}

float Primitive::computeJointK() const
{
	return Constants::getJointK(getGridSize(), getPrimitiveType() == Geometry::GEOMETRY_BALL);
}

void Primitive::setCanSleep(bool _canSleep)
{
	if (_canSleep != canSleep) {
		canSleep = _canSleep;

		if (world != nullptr) {
			world->onPrimitiveCanSleepChanged(this);
		}
	}
}

void Primitive::setCanCollide(bool _canCollide)
{
	bool wasCollideable = !dragging && canCollide;

	if (canCollide != _canCollide) {
		canCollide = _canCollide;

		if (world != nullptr) {
			bool isCollideable = !dragging && canCollide;

			if (wasCollideable != isCollideable) {
				world->onPrimitiveCanCollideChanged(this);
			}
		}
	}
}

void Primitive::setFriction(float _friction)
{
	if (_friction != friction) {
		friction = _friction;

		if (world != nullptr) {
			world->onPrimitiveContactParametersChanged(this);
		}
	}
}

void Primitive::setElasticity(float _elasticity)
{
	if (_elasticity != elasticity) {
		elasticity = _elasticity;

		if (world != nullptr) {
			world->onPrimitiveContactParametersChanged(this);
		}
	}
}

CoordinateFrame Primitive::getFaceCoordInObject(NormalId objectFace)
{
	return CoordinateFrame(normalIdToMatrix3(objectFace), normalIdToVector3(objectFace) * geometry->getGridSize());
}

Face Primitive::getFaceInObject(NormalId objectFace)
{
	Vector3 half = geometry->getGridSize() * 0.5f;

	return Face::fromExtentsSide(Extents(-half, half), objectFace);
}

void Primitive::setVelocity(const Velocity& vel)
{
	body->setVelocity(vel);
}

void Primitive::setSurfaceData(NormalId id, const SurfaceData& newSurfaceData)
{
	if (surfaceData[id] == nullptr && newSurfaceData.isEmpty()) {
		return;
	}

	if (surfaceData[id] != nullptr && *surfaceData[id] == newSurfaceData) {
		return;
	}

	if (newSurfaceData.isEmpty()) {
		delete surfaceData[id];
		surfaceData[id] = nullptr;
	}
	else {
		if (surfaceData[id] == nullptr) {
			surfaceData[id] = new SurfaceData();
		}

		*surfaceData[id] = newSurfaceData;
	}
}

void Primitive::setSurfaceType(NormalId id, SurfaceType newSurfaceType)
{
	if (this->surfaceType[id] != newSurfaceType) {
		this->surfaceType[id] = newSurfaceType;
	}
}

Extents Primitive::computeFuzzyExtents() const
{
	const Matrix3& rotation = body->getCoordinateFrame().rotation;
	const Vector3& translation = body->getCoordinateFrame().translation;

	Extents extents = Extents::fromCenterCorner(translation, geometry->getCenterToCorner(rotation));
	extents.expand(0.01f);

	return extents;
}

const Extents& Primitive::getFastFuzzyExtents() const
{
	if (fuzzyExtentsStateId != body->getStateIndex()) {
		fuzzyExtents = computeFuzzyExtents();
		fuzzyExtentsStateId = body->getStateIndex();
	}

	return fuzzyExtents;
}

bool Primitive::hasCurrentFastFuzzyExtents() const
{
	return body->hasCurrentPV() && fuzzyExtentsStateId == body->getStateIndex();
}

Joint* Primitive::getFirstJoint() const
{
	return static_cast<Joint*>(joints.first);
}

Contact* Primitive::getFirstContact()
{
	return static_cast<Contact*>(contacts.first);
}

Contact* Primitive::getNextContact(Contact* prev)
{
	return static_cast<Contact*>(prev->getNext(this));
}

Joint* Primitive::getNextJoint(Joint* prev) const
{
	return static_cast<Joint*>(prev->getNext(this));
}

RigidJoint* Primitive::getFirstRigidAt(Edge* start)
{
	while (start != nullptr) {
		if (RigidJoint::isRigidJoint(start)) {
			return static_cast<RigidJoint*>(start);
		}

		start = getNextEdge(start);
	}

	return nullptr;
}

RigidJoint* Primitive::getFirstRigid()
{
	return getFirstRigidAt(getFirstEdge());
}

RigidJoint* Primitive::getNextRigid(RigidJoint* prev)
{
	return getFirstRigidAt(getNextEdge(prev));
}

Joint* Primitive::getJoint(Primitive* p0, Primitive* p1)
{
	Primitive* shortest = p0->joints.num < p1->joints.num ? p0 : p1;

	for (Joint* joint = shortest->getFirstJoint(); joint != nullptr; joint = shortest->getNextJoint(joint)) {
		if ((p0 == joint->getPrimitive(0) && p1 == joint->getPrimitive(1)) ||
			(p0 == joint->getPrimitive(1) && p1 == joint->getPrimitive(0))) {
			return joint;
		}
	}

	return nullptr;
}

Contact* Primitive::getContact(Primitive* p0, Primitive* p1)
{
	return p0->world->contactPairs.find(p0, p1);
}

void Primitive::prefetchContact(Primitive* p0, Primitive* p1)
{
	p0->world->contactPairs.prefetch(p0, p1);
}

Geometry* Primitive::newGeometry(Geometry::GeometryType geometryType)
{
	switch (geometryType) {
	case Geometry::GEOMETRY_BALL:
		return new Ball();
	case Geometry::GEOMETRY_BLOCK:
		return new Block();
	default:
		return Geometry::nullGeometry();
	}
}

Primitive::~Primitive()
{
	if (geometry->getGeometryType() != Geometry::GEOMETRY_NONE) {
		delete geometry;
		delete body;
	}

	for (int i = 0; i < 6; i++) {
		delete surfaceData[i];
	}
}

bool Primitive::hitTest(const Ray& worldRay, Vector3& worldHitPoint, bool& inside)
{
	Ray localRay = body->getCoordinateFrame().toObjectSpace(worldRay);
	Vector3 localHitPoint;

	if (geometry->hitTest(localRay, localHitPoint, inside)) {
		worldHitPoint = body->getCoordinateFrame().pointToWorldSpace(localHitPoint);
		return true;
	}

	return false;
}

void Primitive::setAnchor(bool _anchored)
{
	bool have = anchorObject != nullptr;

	anchored = _anchored;

	bool wanted = _anchored || dragging;

	if (wanted != have) {
		if (wanted) {
			anchorObject = new Anchor(this);

			if (world != nullptr) {
				world->onPrimitiveAddedAnchor(this);
			}
		}
		else {
			delete anchorObject;
			anchorObject = nullptr;

			if (world != nullptr) {
				world->onPrimitiveRemovedAnchor(this);
			}
		}
	}
}

Face Primitive::getFaceInWorld(NormalId objectFace)
{
	return getFaceInObject(objectFace).toWorldSpace(body->getCoordinateFrame());
}

void Primitive::setCoordinateFrame(const CoordinateFrame& cFrame)
{
	if (cFrame != body->getCoordinateFrame()) {
		Assembly* assembly = getAssembly();

		if (assembly == nullptr) {
			body->setCoordinateFrame(cFrame);
			myOwner->notifyMoved();

			if (world != nullptr) {
				world->onPrimitiveExtentsChanged(this);
			}
		}
		else if (assembly->getAssemblyPrimitive() == this) {
			body->setCoordinateFrame(cFrame);
			assembly->notifyMoved();
			world->onAssemblyExtentsChanged(assembly);

			if (!anchored) {
				world->ticklePrimitive(this, false);
			}
		}
	}
}

const CoordinateFrame& Primitive::getCoordinateFrame() const
{
	if (FrameInterpolator::isRendering()) {
		return renderInterpolator.sample(body->getCoordinateFrame());
	}

	return body->getCoordinateFrame();
}

CoordinateFrame Primitive::getGridCorner() const
{
	const CoordinateFrame& gridCorner = body->getCoordinateFrame();

	return CoordinateFrame(gridCorner.rotation, gridCorner.pointToWorldSpace(-(geometry->getGridSize() * 0.5f)));
}

Primitive::Primitive(Geometry::GeometryType geometryType)
	: guidSetExternally(false), sizeMultiplier(1), preferredRoot(false), customMass(0.0f), worldIndex(-1), world(nullptr), clump(nullptr), clumpIndex(-1),
	  clumpDepth(-1), traverseId(-1), spatialNodes(nullptr), oldSpatialMin(), oldSpatialMax(), fuzzyExtents(),
	  fuzzyExtentsStateId(-2), geometry(newGeometry(geometryType)), body(new Body()), myOwner(nullptr),
	  anchorObject(nullptr), dragging(false), anchored(false), canCollide(true), canSleep(true), friction(0),
	  elasticity(0.75f), controller(NullController::getStaticNullController()), JointK(this, &Primitive::computeJointK)
{
	for (int i = 0; i < 6; i++) {
		surfaceType[i] = NO_SURFACE;
		surfaceData[i] = nullptr;
	}
}

Vector3 Primitive::clipToSafeSize(const Vector3& newSize)
{
	Vector3 answer = newSize.min(Vector3(512.0f, 512.0f, 512.0f));

	if (answer.x * answer.y * answer.z > 1000000.0f) {
		answer.y = floor(1000000.0f / (answer.x * answer.z));
	}

	return answer;
}

void Primitive::setGridSize(const Vector3& gridSize)
{
	Vector3 protectedSize = clipToSafeSize(gridSize);

	if (protectedSize != geometry->getGridSize()) {
		fuzzyExtentsStateId = -2;
		geometry->setGridSize(protectedSize);

		float effectiveMass = customMass > 0.0f ? customMass : geometry->getGridVolume();
		if (effectiveMass <= 0.0f) {
			effectiveMass = 1.0e-4f;
		}
		body->setMass(effectiveMass);
		body->setMoment(geometry->getMoment(effectiveMass));

		JointK.setDirty();

		if (world != nullptr) {
			world->onPrimitiveExtentsChanged(this);
		}

		JointK.setDirty();
	}
}

void Primitive::setDragging(bool _dragging)
{
	if (dragging != _dragging) {
		bool wasCollideable = !dragging && canCollide;

		dragging = _dragging;
		setAnchor(anchored);

		if (world != nullptr) {
			bool isCollideable = !dragging && canCollide;

			if (isCollideable != wasCollideable) {
				world->onPrimitiveCanCollideChanged(this);
			}
		}
	}
}

void Primitive::setGridCorner(const CoordinateFrame& gridCorner)
{
	Vector3 gridCenter = geometry->getGridSize() * 0.5f;

	setCoordinateFrame(CoordinateFrame(gridCorner.rotation, gridCorner.pointToWorldSpace(gridCenter)));
}

void Primitive::setPV(const PV& pv)
{
	body->setVelocity(pv.velocity);
	setCoordinateFrame(pv.position);
}

void Primitive::setController(Controller* _controller)
{
	if (_controller == nullptr) {
		_controller = NullController::getStaticNullController();
	}

	if (controller != _controller) {
		controller = _controller;
	}
}

void Primitive::setPrimitiveType(Geometry::GeometryType geometryType)
{
	if (geometry->getGeometryType() != geometryType) {
		Vector3 oldSize = geometry->getGridSize();

		delete geometry;
		geometry = newGeometry(geometryType);

		if (world != nullptr) {
			world->onPrimitiveGeometryTypeChanged(this);
		}

		setGridSize(oldSize);
		JointK.setDirty();
	}
}

} // namespace RBX
