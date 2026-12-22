#include "AnimationEditorPane.h"

#include "DocView.h"
#include "HtmlView.h"
#include "MainFrm.h"
#include "Roblox.h"
#include "RobloxDoc.h"
#include "humanoid/Humanoid.h"
#include "rbxgraphics/Adorn.h"
#include "util/ContentProvider.h"
#include "util/Http.h"
#include "util/NormalId.h"
#include "util/SurfaceType.h"
#include "v8datamodel/BrickColor.h"
#include "v8datamodel/DataModel.h"
#include "v8datamodel/Decal.h"
#include "v8datamodel/JointInstance.h"
#include "v8datamodel/ModelInstance.h"
#include "v8datamodel/MouseCommand.h"
#include "v8datamodel/PartInstance.h"
#include "v8datamodel/Selection.h"
#include "v8datamodel/Workspace.h"
#include "v8kernel/Body.h"
#include "v8world/Assembly2.h"

#include <G3D/LineSegment.h>
#include <G3D/Matrix3.h>
#include <G3D/Plane.h>
#include <G3D/Vector3.h>
#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QDoubleSpinBox>
#include <QFile>
#include <QFileDialog>
#include <QFormLayout>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QHideEvent>
#include <QJsonDocument>
#include <QJsonObject>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPolygonF>
#include <QPushButton>
#include <QShortcut>
#include <QSplitter>
#include <QTextEdit>
#include <QTimer>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>
#include <sstream>

namespace {

constexpr double kDegToRad = 3.14159265358979323846 / 180.0;
constexpr int kHeaderWidth = 156;
constexpr int kRulerHeight = 24;
constexpr int kSummaryRowHeight = 22;
constexpr int kRowHeight = 24;
constexpr int kRightPad = 16;

std::string sanitizeFilename(const std::string& name)
{
	std::string out;
	for (char c : name) {
		if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '-') {
			out.push_back(c);
		}
		else if (c == ' ') {
			out.push_back('_');
		}
	}
	return out.empty() ? "VentusAnimation" : out;
}

std::string partNameToJointName(const std::string& partName)
{
	if (partName == "HumanoidRootPart" || partName == "Torso") {
		return "RootJoint";
	}
	if (partName == "Head") {
		return "Neck";
	}
	if (partName == "Right Arm") {
		return "Right Shoulder";
	}
	if (partName == "Left Arm") {
		return "Left Shoulder";
	}
	if (partName == "Right Leg") {
		return "Right Hip";
	}
	if (partName == "Left Leg") {
		return "Left Hip";
	}
	return "";
}

QString jointNameToDisplayName(const std::string& jointName)
{
	if (jointName == "RootJoint") {
		return QStringLiteral("Torso");
	}
	if (jointName == "Neck") {
		return QStringLiteral("Head");
	}
	if (jointName == "Right Shoulder") {
		return QStringLiteral("Right Arm");
	}
	if (jointName == "Left Shoulder") {
		return QStringLiteral("Left Arm");
	}
	if (jointName == "Right Hip") {
		return QStringLiteral("Right Leg");
	}
	if (jointName == "Left Hip") {
		return QStringLiteral("Left Leg");
	}
	return QString::fromStdString(jointName);
}

void applyJointTargetCFrame(RBX::AutoJoint* j, RBX::PartInstance* p0, RBX::PartInstance* p1, const G3D::CoordinateFrame& c0)
{
	if (!j || !p0 || !p1) {
		return;
	}
	G3D::CoordinateFrame targetCF = p0->getCoordinateFrame() * c0 * j->getC1().inverse();
	if (j->getName() == "RootJoint") {
		RBX::Primitive* p1Prim = p1->getPrimitive();
		RBX::Assembly* asmPtr = p1Prim ? p1Prim->getAssembly() : nullptr;
		if (asmPtr != nullptr && asmPtr->getAssemblyPrimitive() != p1Prim) {
			p1Prim->getBody()->setCoordinateFrame(targetCF);
			if (auto* owner = p1Prim->getOwner()) {
				owner->notifyMoved();
			}
			return;
		}
	}
	p1->setCoordinateFrame(targetCF);
}

// ============================================================================
// Direct 3D Viewport Rotation Gizmo (MouseCommand)
// ============================================================================

static double wrapDegrees(double d)
{
	while (d > 180.0) {
		d -= 360.0;
	}
	while (d < -180.0) {
		d += 360.0;
	}
	return d;
}

static float rayToSegmentDistance(const G3D::Ray& ray, const G3D::Vector3& a, const G3D::Vector3& b)
{
	G3D::Vector3 d1 = ray.direction;
	G3D::Vector3 d2 = b - a;
	G3D::Vector3 r = ray.origin - a;
	float e = d2.dot(d2);
	if (e <= 1e-6f) {
		float t = std::max(0.0f, -r.dot(d1));
		return (ray.origin + d1 * t - a).magnitude();
	}
	float aa = d1.dot(d1);
	float bb = d1.dot(d2);
	float c = d1.dot(r);
	float f = d2.dot(r);
	float denom = aa * e - bb * bb;
	float s = 0.0f;
	float t = 0.0f;
	if (std::fabs(denom) > 1e-6f) {
		s = (bb * f - c * e) / denom;
		if (s < 0.0f) {
			s = 0.0f;
		}
	}
	t = std::clamp((bb * s + f) / e, 0.0f, 1.0f);
	s = std::max(0.0f, bb * t - c);
	return ((ray.origin + d1 * s) - (a + d2 * t)).magnitude();
}

static constexpr char sAnimJointRotateCmd[] = "AnimJointRotate";

static const RBX::Name& animJointRotateCmdName()
{
	static const RBX::Name& kName = RBX::Name::declare(sAnimJointRotateCmd, 9991);
	return kName;
}

class AnimJointRotateCommand : public RBX::MouseCommand
{
public:
	enum class Mode
	{
		Rotate = 1,
		Move = 2,
	};

	struct Callbacks
	{
		std::function<bool(G3D::CoordinateFrame& pivotCF, G3D::Matrix3& jointBasis, std::string& jointName)> queryPivot;
		std::function<VentusAnim::JointPose(const std::string& jointName)> getPose;
		std::function<void(const std::string& jointName, double rx, double ry, double rz, double px, double py, double pz, bool commitKey)> setPose;
		std::function<void(const std::string& jointName)> selectJoint;
		std::function<RBX::ModelInstance*()> getRig;
		std::function<double()> getAngleSnap;
		std::function<int()> getMode;
	};

	AnimJointRotateCommand(RBX::Workspace* ws, Callbacks cb)
		: RBX::MouseCommand(ws), m_cb(std::move(cb))
	{
	}

	const RBX::Name& getName() const override
	{
		return animJointRotateCmdName();
	}

	bool shouldRender3dAdorn() const override { return true; }

	static float ringRadiusForJoint(const std::string& jname)
	{
		return (jname == "RootJoint") ? 2.5f : 1.95f;
	}

	void render3dAdorn(RBX::Adorn* adorn) override
	{
		G3D::CoordinateFrame pivotCF;
		G3D::Matrix3 basis;
		std::string jname;
		if (!m_cb.queryPivot || !m_cb.queryPivot(pivotCF, basis, jname)) {
			return;
		}

		const bool isMoveMode = (m_cb.getMode && m_cb.getMode() == static_cast<int>(Mode::Move));

		static const G3D::Color4 axisColors[3] = {
			G3D::Color4(0.92f, 0.22f, 0.22f, 1.0f), // X red
			G3D::Color4(0.18f, 0.78f, 0.28f, 1.0f), // Y green
			G3D::Color4(0.12f, 0.52f, 0.98f, 1.0f), // Z blue
		};
		static const G3D::Color4 highlightColor(1.0f, 0.80f, 0.05f, 1.0f);

		// NOTE: AdornRbxGfx::lineSegment() is an empty no-op in this engine, so render
		// crisp oriented 3D box segments (same Adorn::box path as SelectionBox).
		if (isMoveMode) {
			constexpr float kShaftLen = 2.0f;
			for (int axis = 0; axis < 3; ++axis) {
				G3D::Vector3 axisDir = basis.getColumn(axis);
				G3D::Vector3 u = basis.getColumn((axis + 1) % 3);
				G3D::Vector3 v = basis.getColumn((axis + 2) % 3);
				bool hot = (axis == m_dragAxis || (m_dragAxis < 0 && axis == m_hoverAxis));
				const G3D::Color4& col = hot ? highlightColor : axisColors[axis];
				const float thick = hot ? 0.032f : 0.020f;

				G3D::Matrix3 segRot;
				segRot.setColumn(0, axisDir);
				segRot.setColumn(1, u);
				segRot.setColumn(2, v);
				adorn->setObjectToWorldMatrix(G3D::CoordinateFrame(segRot, pivotCF.translation + axisDir * (kShaftLen * 0.5f)));
				adorn->box(
					G3D::AABox(G3D::Vector3(-kShaftLen * 0.5f, -thick, -thick), G3D::Vector3(kShaftLen * 0.5f, thick, thick)),
					col,
					G3D::Color4::clear()
				);

				// Tip arrowhead block
				const float tipR = hot ? 0.11f : 0.085f;
				adorn->setObjectToWorldMatrix(G3D::CoordinateFrame(segRot, pivotCF.translation + axisDir * kShaftLen));
				adorn->box(
					G3D::AABox(G3D::Vector3(-tipR, -tipR, -tipR), G3D::Vector3(tipR, tipR, tipR)),
					col,
					G3D::Color4::clear()
				);
			}
		}
		else {
			constexpr int kSegs = 36;
			const float kRadius = ringRadiusForJoint(jname);
			constexpr float kTwoPi = 6.283185307f;

			for (int axis = 0; axis < 3; ++axis) {
				G3D::Vector3 axisDir = basis.getColumn(axis);
				G3D::Vector3 u = basis.getColumn((axis + 1) % 3);
				G3D::Vector3 v = basis.getColumn((axis + 2) % 3);
				bool hot = (axis == m_dragAxis || (m_dragAxis < 0 && axis == m_hoverAxis));
				const G3D::Color4& col = hot ? highlightColor : axisColors[axis];
				const float thick = hot ? 0.030f : 0.018f;

				G3D::Vector3 prev = pivotCF.translation + (u * std::cos(0.0f) + v * std::sin(0.0f)) * kRadius;
				for (int i = 1; i <= kSegs; ++i) {
					float ang = kTwoPi * (static_cast<float>(i) / static_cast<float>(kSegs));
					G3D::Vector3 next = pivotCF.translation + (u * std::cos(ang) + v * std::sin(ang)) * kRadius;
					G3D::Vector3 delta = next - prev;
					float len = delta.magnitude();
					if (len > 1e-4f) {
						G3D::Vector3 tangent = delta / len;
						G3D::Vector3 normal = axisDir.cross(tangent).directionOrZero();
						G3D::Matrix3 segRot;
						segRot.setColumn(0, tangent);
						segRot.setColumn(1, normal);
						segRot.setColumn(2, axisDir);
						G3D::CoordinateFrame segCF(segRot, (prev + next) * 0.5f);
						adorn->setObjectToWorldMatrix(segCF);
						const float halfLen = len * 0.53f;
						adorn->box(
							G3D::AABox(G3D::Vector3(-halfLen, -thick, -thick), G3D::Vector3(halfLen, thick, thick)),
							col,
							G3D::Color4::clear()
						);
					}
					prev = next;
				}
			}
		}

		// Small subtle center pivot dot
		adorn->setObjectToWorldMatrix(G3D::CoordinateFrame(pivotCF.translation));
		adorn->sphere(G3D::Sphere(G3D::Vector3::zero(), 0.06f), G3D::Color4(0.0f, 0.47f, 0.84f, 1.0f), G3D::Color4::clear());
	}

	void onMouseIdle(const RBX::UIEvent& uiEvent) override
	{
		if (m_dragAxis < 0) {
			m_hoverAxis = hitTestActive(getUnitMouseRay(uiEvent));
		}
	}

	RBX::MouseCommand* onMouseDown(const RBX::UIEvent& uiEvent) override
	{
		G3D::Ray ray = getUnitMouseRay(uiEvent);
		const int modeVal = m_cb.getMode ? m_cb.getMode() : static_cast<int>(Mode::Rotate);
		const bool isMoveMode = (modeVal == static_cast<int>(Mode::Move));
		int axis = hitTestActive(ray);
		G3D::CoordinateFrame pivotCF;
		G3D::Matrix3 basis;
		std::string jname;

		if (axis >= 0 && m_cb.queryPivot && m_cb.queryPivot(pivotCF, basis, jname)) {
			G3D::Vector3 axisWorld = basis.getColumn(axis);
			if (isMoveMode) {
				float startT = 0.0f;
				if (closestPointOnAxis(ray, pivotCF.translation, axisWorld, startT)) {
					m_dragAxis = axis;
					m_dragMode = Mode::Move;
					m_dragJoint = jname;
					m_dragPivot = pivotCF.translation;
					m_dragAxisWorld = axisWorld;
					m_dragStartAxisT = startT;
					m_dragStartPose = m_cb.getPose ? m_cb.getPose(jname) : VentusAnim::JointPose{};
					m_dragMoved = false;
					capture();
					return this;
				}
			}
			else {
				G3D::Vector3 startPt;
				if (intersectPlane(ray, pivotCF.translation, axisWorld, startPt)) {
					m_dragAxis = axis;
					m_dragMode = Mode::Rotate;
					m_dragJoint = jname;
					m_dragPivot = pivotCF.translation;
					m_dragAxisWorld = axisWorld;
					m_dragStartVec = (startPt - pivotCF.translation).directionOrZero();
					m_dragStartPose = m_cb.getPose ? m_cb.getPose(jname) : VentusAnim::JointPose{};
					m_dragStartRot = G3D::Matrix3::fromEulerAnglesXYZ(
						static_cast<float>(m_dragStartPose.rx * kDegToRad),
						static_cast<float>(m_dragStartPose.ry * kDegToRad),
						static_cast<float>(m_dragStartPose.rz * kDegToRad)
					);
					m_dragMoved = false;
					capture();
					return this;
				}
			}
		}

		// Click on a rig limb to select its joint track
		G3D::Vector3 hitWorld;
		if (RBX::PartInstance* part = getPart(uiEvent, nullptr, hitWorld)) {
			RBX::ModelInstance* rig = m_cb.getRig ? m_cb.getRig() : nullptr;
			if (rig && part->isDescendentOf(rig)) {
				std::string mapped = partNameToJointName(part->getName());
				if (!mapped.empty() && m_cb.selectJoint) {
					m_cb.selectJoint(mapped);
				}
			}
		}

		return this;
	}

	void onMouseMove(const RBX::UIEvent& uiEvent) override
	{
		G3D::Ray ray = getUnitMouseRay(uiEvent);
		if (m_dragAxis < 0) {
			m_hoverAxis = hitTestActive(ray);
			return;
		}
		if (m_dragMode == Mode::Move) {
			float curT = 0.0f;
			if (!closestPointOnAxis(ray, m_dragPivot, m_dragAxisWorld, curT)) {
				return;
			}
			double delta = static_cast<double>(curT - m_dragStartAxisT);
			double px = m_dragStartPose.px;
			double py = m_dragStartPose.py;
			double pz = m_dragStartPose.pz;
			if (m_dragAxis == 0) {
				px += delta;
			}
			else if (m_dragAxis == 1) {
				py += delta;
			}
			else {
				pz += delta;
			}
			m_dragMoved = true;
			if (m_cb.setPose) {
				m_cb.setPose(m_dragJoint, m_dragStartPose.rx, m_dragStartPose.ry, m_dragStartPose.rz, px, py, pz, false);
			}
			return;
		}

		G3D::Vector3 curPt;
		if (!intersectPlane(ray, m_dragPivot, m_dragAxisWorld, curPt)) {
			return;
		}
		G3D::Vector3 curVec = (curPt - m_dragPivot).directionOrZero();
		if (curVec.squaredLength() < 1e-6f || m_dragStartVec.squaredLength() < 1e-6f) {
			return;
		}
		float sinA = m_dragStartVec.cross(curVec).dot(m_dragAxisWorld);
		float cosA = m_dragStartVec.dot(curVec);
		double deltaDeg = std::atan2(sinA, cosA) * (180.0 / 3.14159265358979323846);
		double snapDeg = m_cb.getAngleSnap ? m_cb.getAngleSnap() : 0.0;
		if (snapDeg > 0.0) {
			deltaDeg = std::round(deltaDeg / snapDeg) * snapDeg;
		}

		// Left-multiply in parent joint pivot (baseC0) frame so each ring ALWAYS rotates around its exact drawn axis!
		const G3D::Vector3 localAxis =
			(m_dragAxis == 0) ? G3D::Vector3::unitX() : (m_dragAxis == 1) ? G3D::Vector3::unitY() : G3D::Vector3::unitZ();
		G3D::Matrix3 newRot =
			G3D::Matrix3::fromAxisAngle(localAxis, static_cast<float>(deltaDeg * kDegToRad)) * m_dragStartRot;
		float ex = 0.0f;
		float ey = 0.0f;
		float ez = 0.0f;
		newRot.toEulerAnglesXYZ(ex, ey, ez);
		constexpr double kRadToDeg = 180.0 / 3.14159265358979323846;

		m_dragMoved = true;
		if (m_cb.setPose) {
			m_cb.setPose(
				m_dragJoint,
				ex * kRadToDeg,
				ey * kRadToDeg,
				ez * kRadToDeg,
				m_dragStartPose.px,
				m_dragStartPose.py,
				m_dragStartPose.pz,
				false
			);
		}
	}

	RBX::MouseCommand* onMouseUp(const RBX::UIEvent& uiEvent) override
	{
		if (m_dragAxis >= 0) {
			if (m_dragMoved && m_cb.setPose && m_cb.getPose) {
				VentusAnim::JointPose cur = m_cb.getPose(m_dragJoint);
				m_cb.setPose(m_dragJoint, cur.rx, cur.ry, cur.rz, cur.px, cur.py, cur.pz, true);
			}
			m_dragAxis = -1;
			m_dragMoved = false;
			releaseCapture();
		}
		return this;
	}

private:
	static bool intersectPlane(const G3D::Ray& ray, const G3D::Vector3& origin, const G3D::Vector3& normal, G3D::Vector3& out)
	{
		float denom = ray.direction.dot(normal);
		if (std::fabs(denom) < 1e-4f) {
			return false;
		}
		float t = (origin - ray.origin).dot(normal) / denom;
		if (t < 0.0f) {
			return false;
		}
		out = ray.origin + ray.direction * t;
		return true;
	}

	static bool closestPointOnAxis(const G3D::Ray& ray, const G3D::Vector3& axisOrigin, const G3D::Vector3& axisDir, float& outT)
	{
		float b = axisDir.dot(ray.direction);
		float denom = 1.0f - b * b;
		if (std::fabs(denom) < 1e-3f) {
			return false;
		}
		G3D::Vector3 r = axisOrigin - ray.origin;
		float c = axisDir.dot(r);
		float f = ray.direction.dot(r);
		outT = (b * f - c) / denom;
		return std::isfinite(outT);
	}

	int hitTestActive(const G3D::Ray& ray) const
	{
		const bool isMoveMode = (m_cb.getMode && m_cb.getMode() == static_cast<int>(Mode::Move));
		return isMoveMode ? hitTestArrows(ray) : hitTestRings(ray);
	}

	int hitTestArrows(const G3D::Ray& ray) const
	{
		G3D::CoordinateFrame pivotCF;
		G3D::Matrix3 basis;
		std::string jname;
		if (!m_cb.queryPivot || !m_cb.queryPivot(pivotCF, basis, jname)) {
			return -1;
		}
		int bestAxis = -1;
		float bestDist = 0.25f;
		for (int axis = 0; axis < 3; ++axis) {
			G3D::Vector3 axisDir = basis.getColumn(axis);
			float d = rayToSegmentDistance(ray, pivotCF.translation, pivotCF.translation + axisDir * 2.1f);
			if (d < bestDist) {
				bestDist = d;
				bestAxis = axis;
			}
		}
		return bestAxis;
	}

	int hitTestRings(const G3D::Ray& ray) const
	{
		G3D::CoordinateFrame pivotCF;
		G3D::Matrix3 basis;
		std::string jname;
		if (!m_cb.queryPivot || !m_cb.queryPivot(pivotCF, basis, jname)) {
			return -1;
		}
		constexpr int kSegs = 40;
		const float kRadius = ringRadiusForJoint(jname);
		constexpr float kTwoPi = 6.283185307f;

		int bestAxis = -1;
		float bestDist = (jname == "RootJoint") ? 0.34f : 0.28f;
		for (int axis = 0; axis < 3; ++axis) {
			G3D::Vector3 u = basis.getColumn((axis + 1) % 3);
			G3D::Vector3 v = basis.getColumn((axis + 2) % 3);
			G3D::Vector3 prev = pivotCF.translation + (u * std::cos(0.0f) + v * std::sin(0.0f)) * kRadius;
			for (int i = 1; i <= kSegs; ++i) {
				float ang = kTwoPi * (static_cast<float>(i) / static_cast<float>(kSegs));
				G3D::Vector3 next = pivotCF.translation + (u * std::cos(ang) + v * std::sin(ang)) * kRadius;
				float d = rayToSegmentDistance(ray, prev, next);
				if (d < bestDist) {
					bestDist = d;
					bestAxis = axis;
				}
				prev = next;
			}
		}
		return bestAxis;
	}

	Callbacks m_cb;
	Mode m_dragMode = Mode::Rotate;
	int m_hoverAxis = -1;
	int m_dragAxis = -1;
	bool m_dragMoved = false;
	float m_dragStartAxisT = 0.0f;
	std::string m_dragJoint;
	G3D::Vector3 m_dragPivot;
	G3D::Vector3 m_dragAxisWorld;
	G3D::Vector3 m_dragStartVec;
	G3D::Matrix3 m_dragStartRot = G3D::Matrix3::identity();
	VentusAnim::JointPose m_dragStartPose;
};

} // namespace

// ============================================================================
// Multi-Track Per-Joint Dope Sheet Timeline Widget
// ============================================================================

class TimelineWidget : public QWidget
{
public:
	explicit TimelineWidget(QWidget* parent = nullptr) : QWidget(parent)
	{
		setMinimumHeight(kRulerHeight + kSummaryRowHeight + 6 * kRowHeight + 8);
		setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
		setMouseTracking(true);
		setFocusPolicy(Qt::ClickFocus);
	}

	void setData(
		const VentusAnim::AnimationClip* clip,
		const std::vector<std::string>& tracks,
		const std::string& activeJoint,
		const std::set<SelectedKeyRef>* selectedKeys,
		double playhead,
		const QString& rigName = QStringLiteral("R6Rig")
	)
	{
		m_clip = clip;
		m_tracks = tracks;
		m_activeJoint = activeJoint;
		m_selectedKeys = selectedKeys;
		m_playhead = playhead;
		m_rigName = rigName.isEmpty() ? QStringLiteral("R6Rig") : rigName;
		const int visibleRows = m_rigExpanded ? static_cast<int>(m_tracks.size()) : 0;
		setMinimumHeight(kRulerHeight + kSummaryRowHeight + std::max(1, visibleRows) * kRowHeight + 6);
		update();
	}

	std::function<void(double)> onScrub;
	std::function<void(const std::string&)> onSelectTrack;
	std::function<void(const std::set<SelectedKeyRef>&, bool movePlayhead)> onSelectionChanged;
	std::function<void(double)> onDragSelectedKeys;

protected:
	void paintEvent(QPaintEvent*) override
	{
		QPainter p(this);
		p.setRenderHint(QPainter::Antialiasing, true);

		const int w = width();
		const int h = height();
		const double dur = (m_clip && m_clip->duration > 0.05) ? m_clip->duration : 2.0;
		const int trackW = std::max(1, w - kHeaderWidth - kRightPad);
		const int rowsTop = kRulerHeight + kSummaryRowHeight;

		auto timeToX = [&](double t) -> double {
			return kHeaderWidth + std::clamp(t / dur, 0.0, 1.0) * trackW;
		};

		auto drawDiamond = [&](double cx, double cy, double r, const QColor& fill, const QColor& border, double borderW) {
			QPolygonF poly;
			poly << QPointF(cx, cy - r)
				 << QPointF(cx + r, cy)
				 << QPointF(cx, cy + r)
				 << QPointF(cx - r, cy);
			p.setBrush(fill);
			p.setPen(QPen(border, borderW));
			p.drawPolygon(poly);
		};

		// Ventus Studio light/neutral theme backgrounds
		p.fillRect(rect(), QColor(0xf8, 0xf9, 0xfa));
		p.fillRect(0, 0, kHeaderWidth, h, QColor(0xf2, 0xf3, 0xf5));
		p.fillRect(0, 0, w, kRulerHeight, QColor(0xed, 0xef, 0xf2));

		QFont smallFont = font();
		smallFont.setPointSize(8);
		p.setFont(smallFont);

		// Top-left header label
		p.setPen(QColor(0x5c, 0x63, 0x70));
		p.drawText(8, 0, kHeaderWidth - 12, kRulerHeight, Qt::AlignVCenter | Qt::AlignLeft, QStringLiteral("Track Hierarchy"));

		// Ruler ticks & subtle vertical grid lines
		double step = 0.25;
		if (dur > 10.0) {
			step = 1.0;
		}
		else if (dur > 4.0) {
			step = 0.5;
		}
		for (double t = 0.0; t <= dur + 1e-4; t += step) {
			int x = static_cast<int>(std::round(timeToX(t)));
			p.setPen(QColor(0xa8, 0xb0, 0xbc));
			p.drawLine(x, 16, x, kRulerHeight);
			p.setPen(QColor(0xe3, 0xe6, 0xeb));
			p.drawLine(x, kRulerHeight, x, h - 1);
			p.setPen(QColor(0x49, 0x50, 0x57));
			const int totalSec = static_cast<int>(std::round(t));
			const QString label = (step < 1.0)
									  ? QString::number(t, 'f', 2)
									  : QStringLiteral("%1:%2").arg(totalSec / 60).arg(totalSec % 60, 2, 10, QLatin1Char('0'));
			p.drawText(x - 18, 2, 36, 14, Qt::AlignCenter, label);
		}

		// Summary diamond row directly below ruler
		p.fillRect(0, kRulerHeight, kHeaderWidth, kSummaryRowHeight, QColor(0xe9, 0xec, 0xef));
		p.fillRect(kHeaderWidth, kRulerHeight, w - kHeaderWidth, kSummaryRowHeight, QColor(0xf1, 0xf3, 0xf5));
		p.setPen(QColor(0xd0, 0xd4, 0xda));
		p.drawLine(0, rowsTop - 1, w, rowsTop - 1);

		// Collapsible rig header label in summary row
		QFont boldFont = smallFont;
		boldFont.setBold(true);
		p.setFont(boldFont);
		p.setPen(QColor(0x1f, 0x23, 0x28));
		const QString arrow = m_rigExpanded ? QStringLiteral("▾ ") : QStringLiteral("▸ ");
		p.drawText(8, kRulerHeight, kHeaderWidth - 12, kSummaryRowHeight, Qt::AlignVCenter | Qt::AlignLeft, arrow + m_rigName);
		p.setFont(smallFont);

		if (m_clip) {
			const double sumCy = kRulerHeight + kSummaryRowHeight * 0.5;
			for (const auto& kf : m_clip->keyframes) {
				if (kf.poses.empty()) {
					continue;
				}
				double kx = timeToX(kf.time);
				bool anySel = false;
				if (m_selectedKeys) {
					for (const auto& [jname, _] : kf.poses) {
						if (m_selectedKeys->count(SelectedKeyRef{jname, kf.time})) {
							anySel = true;
							break;
						}
					}
				}
				drawDiamond(
					kx,
					sumCy,
					5.5,
					anySel ? QColor(0x00, 0x78, 0xd7) : QColor(0x49, 0x50, 0x57),
					anySel ? QColor(0x00, 0x45, 0x78) : QColor(0xff, 0xff, 0xff),
					anySel ? 1.4 : 1.0
				);
			}
		}

		// Per-joint rows (indented under rig; Torso/RootJoint at top, limbs slightly further indented)
		const int rowCount = m_rigExpanded ? static_cast<int>(m_tracks.size()) : 0;
		for (int row = 0; row < rowCount; ++row) {
			const int y0 = rowsTop + row * kRowHeight;
			const int cy = y0 + kRowHeight / 2;
			const std::string& jname = m_tracks[row];
			const bool isActive = (jname == m_activeJoint);
			const bool isRoot = (jname == "RootJoint");

			if (isActive) {
				p.fillRect(0, y0, kHeaderWidth, kRowHeight, QColor(0xd9, 0xeb, 0xf9));
				p.fillRect(0, y0, 3, kRowHeight, QColor(0x00, 0x78, 0xd7));
				p.fillRect(kHeaderWidth, y0, w - kHeaderWidth, kRowHeight, QColor(0xee, 0xf5, 0xfc));
			}
			else if (row % 2 == 1) {
				p.fillRect(kHeaderWidth, y0, w - kHeaderWidth, kRowHeight, QColor(0xf4, 0xf5, 0xf7));
			}

			// Row divider
			p.setPen(QColor(0xdc, 0xe0, 0xe5));
			p.drawLine(0, y0 + kRowHeight - 1, w, y0 + kRowHeight - 1);

			// Indented display label (Torso at level 1, limbs at level 2)
			const int indent = isRoot ? 18 : 30;
			p.setPen(isActive ? QColor(0x00, 0x45, 0x78) : (isRoot ? QColor(0x1f, 0x23, 0x28) : QColor(0x3b, 0x40, 0x48)));
			if (isRoot) {
				p.setFont(boldFont);
			}
			p.drawText(indent, y0, kHeaderWidth - indent - 6, kRowHeight, Qt::AlignVCenter | Qt::AlignLeft, jointNameToDisplayName(jname));
			if (isRoot) {
				p.setFont(smallFont);
			}

			// Keyframes on this joint's track
			if (m_clip) {
				for (const auto& kf : m_clip->keyframes) {
					if (kf.poses.find(jname) == kf.poses.end()) {
						continue;
					}
					double kx = timeToX(kf.time);
					SelectedKeyRef ref{jname, kf.time};
					bool sel = (m_selectedKeys && m_selectedKeys->find(ref) != m_selectedKeys->end());

					if (kf.interp == VentusAnim::InterpMode::Constant) {
						QColor fill = sel ? QColor(0x00, 0x78, 0xd7) : QColor(0xe5, 0x9b, 0x23);
						p.setBrush(fill);
						p.setPen(QPen(sel ? QColor(0x00, 0x45, 0x78) : QColor(0x8a, 0x56, 0x00), sel ? 1.5 : 1.0));
						p.drawRect(QRectF(kx - 4.5, cy - 4.5, 9.0, 9.0));
					}
					else {
						QColor fill = sel ? QColor(0x00, 0x78, 0xd7) : QColor(0x7a, 0x82, 0x8e);
						QColor border = sel ? QColor(0x00, 0x45, 0x78) : QColor(0x49, 0x50, 0x57);
						drawDiamond(kx, cy, sel ? 6.0 : 5.2, fill, border, sel ? 1.5 : 1.0);
					}
				}
			}
		}

		// Borders & separators
		p.setBrush(Qt::NoBrush);
		p.setPen(QColor(0xc5, 0xc9, 0xd0));
		p.drawLine(kHeaderWidth, 0, kHeaderWidth, h);
		p.drawLine(0, kRulerHeight, w, kRulerHeight);
		p.drawRect(0, 0, w - 1, h - 1);

		// Crisp blue vertical playhead line with top cap
		double px = timeToX(m_playhead);
		p.setPen(QPen(QColor(0x00, 0x78, 0xd7), 2.0));
		p.drawLine(QPointF(px, 0), QPointF(px, h));
		QPolygonF cap;
		cap << QPointF(px - 6.0, 0)
			<< QPointF(px + 6.0, 0)
			<< QPointF(px + 6.0, 6.0)
			<< QPointF(px, 12.0)
			<< QPointF(px - 6.0, 6.0);
		p.setBrush(QColor(0x00, 0x78, 0xd7));
		p.setPen(Qt::NoPen);
		p.drawPolygon(cap);

		// Marquee box selection overlay
		if (m_boxSelecting) {
			QRectF box = QRectF(m_boxStart, m_boxEnd).normalized();
			p.fillRect(box, QColor(0x00, 0x78, 0xd7, 36));
			p.setPen(QPen(QColor(0x00, 0x78, 0xd7), 1.2, Qt::DashLine));
			p.drawRect(box);
		}
	}

	void mousePressEvent(QMouseEvent* ev) override
	{
		setFocus();
		if (ev->button() != Qt::LeftButton || !m_clip) {
			return;
		}
		const QPointF pos = ev->position();

		// 1. Clicked on left header column -> toggle rig fold or select joint track
		if (pos.x() < kHeaderWidth) {
			if (pos.y() >= kRulerHeight && pos.y() < kRulerHeight + kSummaryRowHeight) {
				m_rigExpanded = !m_rigExpanded;
				const int visibleRows = m_rigExpanded ? static_cast<int>(m_tracks.size()) : 0;
				setMinimumHeight(kRulerHeight + kSummaryRowHeight + std::max(1, visibleRows) * kRowHeight + 6);
				update();
				return;
			}
			int row = yToRow(pos.y());
			if (m_rigExpanded && row >= 0 && row < static_cast<int>(m_tracks.size()) && onSelectTrack) {
				onSelectTrack(m_tracks[row]);
			}
			return;
		}

		// 2. Clicked on top ruler -> scrub playhead
		if (pos.y() <= kRulerHeight) {
			m_mode = DragMode::Scrub;
			if (onScrub) {
				onScrub(xToTime(pos.x()));
			}
			return;
		}

		// 2b. Clicked on summary diamond row -> select all keys at that timestamp
		if (pos.y() < kRulerHeight + kSummaryRowHeight) {
			const double dur = std::max(0.05, m_clip->duration);
			const int trackW = std::max(1, width() - kHeaderWidth - kRightPad);
			for (const auto& kf : m_clip->keyframes) {
				if (kf.poses.empty()) {
					continue;
				}
				double kx = kHeaderWidth + std::clamp(kf.time / dur, 0.0, 1.0) * trackW;
				if (std::fabs(pos.x() - kx) <= 8.5) {
					std::set<SelectedKeyRef> newSel;
					if ((ev->modifiers() & Qt::ControlModifier) && m_selectedKeys) {
						newSel = *m_selectedKeys;
					}
					for (const auto& [jname, _] : kf.poses) {
						newSel.insert(SelectedKeyRef{jname, kf.time});
					}
					if (onSelectionChanged) {
						onSelectionChanged(newSel, false);
					}
					if (onScrub) {
						onScrub(kf.time);
					}
					m_mode = DragMode::MoveKeys;
					m_lastDragTime = xToTime(pos.x());
					return;
				}
			}
			m_mode = DragMode::Scrub;
			if (onScrub) {
				onScrub(xToTime(pos.x()));
			}
			return;
		}

		// 3. Check if clicked directly on a keyframe diamond
		int row = yToRow(pos.y());
		if (m_rigExpanded && row >= 0 && row < static_cast<int>(m_tracks.size())) {
			const std::string& jointName = m_tracks[row];
			if (onSelectTrack) {
				onSelectTrack(jointName);
			}
			const double dur = std::max(0.05, m_clip->duration);
			const int trackW = std::max(1, width() - kHeaderWidth - kRightPad);
			for (const auto& kf : m_clip->keyframes) {
				if (kf.poses.find(jointName) == kf.poses.end()) {
					continue;
				}
				double kx = kHeaderWidth + std::clamp(kf.time / dur, 0.0, 1.0) * trackW;
				if (std::fabs(pos.x() - kx) <= 8.5) {
					SelectedKeyRef hit{jointName, kf.time};
					std::set<SelectedKeyRef> newSel = m_selectedKeys ? *m_selectedKeys : std::set<SelectedKeyRef>{};
					bool ctrl = (ev->modifiers() & Qt::ControlModifier) != 0;
					if (ctrl) {
						if (newSel.count(hit)) {
							newSel.erase(hit);
						}
						else {
							newSel.insert(hit);
						}
					}
					else if (!newSel.count(hit)) {
						newSel.clear();
						newSel.insert(hit);
					}
					if (onSelectionChanged) {
						onSelectionChanged(newSel, !ctrl);
					}
					m_mode = DragMode::MoveKeys;
					m_lastDragTime = xToTime(pos.x());
					return;
				}
			}
		}

		// 4. Clicked on empty track area -> start marquee box-selection (and move playhead on click)
		m_mode = DragMode::BoxSelect;
		m_boxSelecting = true;
		m_boxStart = pos;
		m_boxEnd = pos;
		m_boxMoved = false;
		update();
	}

	void mouseMoveEvent(QMouseEvent* ev) override
	{
		const QPointF pos = ev->position();
		if (m_mode == DragMode::Scrub) {
			if (onScrub) {
				onScrub(xToTime(pos.x()));
			}
		}
		else if (m_mode == DragMode::MoveKeys) {
			double curTime = xToTime(pos.x());
			double delta = curTime - m_lastDragTime;
			if (std::fabs(delta) >= 1e-4) {
				m_lastDragTime = curTime;
				if (onDragSelectedKeys) {
					onDragSelectedKeys(delta);
				}
			}
		}
		else if (m_mode == DragMode::BoxSelect) {
			m_boxEnd = pos;
			if ((m_boxEnd - m_boxStart).manhattanLength() > 4.0) {
				m_boxMoved = true;
			}
			update();
		}
	}

	void mouseReleaseEvent(QMouseEvent* ev) override
	{
		if (m_mode == DragMode::BoxSelect && m_clip) {
			m_boxSelecting = false;
			if (m_boxMoved) {
				// Select all keyframes inside the marquee rectangle
				QRectF box = QRectF(m_boxStart, m_boxEnd).normalized();
				const double dur = std::max(0.05, m_clip->duration);
				const int trackW = std::max(1, width() - kHeaderWidth - kRightPad);
				std::set<SelectedKeyRef> newSel;
				if (ev->modifiers() & Qt::ControlModifier && m_selectedKeys) {
					newSel = *m_selectedKeys;
				}
				// Also select all keyframes under any summary diamond covered by the marquee
				const double sumCy = kRulerHeight + kSummaryRowHeight * 0.5;
				if (sumCy >= box.top() - 6.0 && sumCy <= box.bottom() + 6.0) {
					for (const auto& kf : m_clip->keyframes) {
						double kx = kHeaderWidth + std::clamp(kf.time / dur, 0.0, 1.0) * trackW;
						if (kx >= box.left() - 6.0 && kx <= box.right() + 6.0) {
							for (const auto& [jname, _] : kf.poses) {
								newSel.insert(SelectedKeyRef{jname, kf.time});
							}
						}
					}
				}
				for (int row = 0; row < (m_rigExpanded ? static_cast<int>(m_tracks.size()) : 0); ++row) {
					double cy = kRulerHeight + kSummaryRowHeight + row * kRowHeight + kRowHeight * 0.5;
					if (cy < box.top() - 6.0 || cy > box.bottom() + 6.0) {
						continue;
					}
					for (const auto& kf : m_clip->keyframes) {
						if (kf.poses.find(m_tracks[row]) == kf.poses.end()) {
							continue;
						}
						double kx = kHeaderWidth + std::clamp(kf.time / dur, 0.0, 1.0) * trackW;
						if (kx >= box.left() - 6.0 && kx <= box.right() + 6.0) {
							newSel.insert(SelectedKeyRef{m_tracks[row], kf.time});
						}
					}
				}
				if (onSelectionChanged) {
					onSelectionChanged(newSel, false);
				}
			}
			else {
				// Simple click on empty track: move playhead there and clear selection
				if (onSelectionChanged) {
					onSelectionChanged({}, false);
				}
				if (onScrub) {
					onScrub(xToTime(ev->position().x()));
				}
			}
			update();
		}
		m_mode = DragMode::None;
	}

private:
	enum class DragMode
	{
		None,
		Scrub,
		MoveKeys,
		BoxSelect,
	};

	int yToRow(double y) const
	{
		const int rowsTop = kRulerHeight + kSummaryRowHeight;
		if (y < rowsTop) {
			return -1;
		}
		return static_cast<int>((y - rowsTop) / kRowHeight);
	}

	double xToTime(double x) const
	{
		const double dur = (m_clip && m_clip->duration > 0.05) ? m_clip->duration : 2.0;
		const int trackW = std::max(1, width() - kHeaderWidth - kRightPad);
		double frac = std::clamp((x - kHeaderWidth) / static_cast<double>(trackW), 0.0, 1.0);
		double t = frac * dur;
		return std::round(t * 30.0) / 30.0;
	}

	const VentusAnim::AnimationClip* m_clip = nullptr;
	std::vector<std::string> m_tracks;
	std::string m_activeJoint;
	const std::set<SelectedKeyRef>* m_selectedKeys = nullptr;
	double m_playhead = 0.0;
	QString m_rigName = QStringLiteral("R6Rig");
	bool m_rigExpanded = true;
	DragMode m_mode = DragMode::None;
	double m_lastDragTime = 0.0;
	bool m_boxSelecting = false;
	bool m_boxMoved = false;
	QPointF m_boxStart;
	QPointF m_boxEnd;
};

// ============================================================================
// AnimationEditorPane
// ============================================================================

AnimationEditorPane::AnimationEditorPane(QWidget* parent) : QWidget(parent)
{
	setFocusPolicy(Qt::StrongFocus);
	m_clip.name = "MyAnimation";
	m_clip.duration = 2.0;
	m_clip.fps = 30;
	m_clip.looped = true;
	m_selectedJoint = "RootJoint";

	m_playTimer = new QTimer(this);
	m_playTimer->setInterval(33);
	QObject::connect(m_playTimer, &QTimer::timeout, this, [this]() { onPlaybackTick(); });

	m_selSyncTimer = new QTimer(this);
	m_selSyncTimer->setInterval(150);
	QObject::connect(m_selSyncTimer, &QTimer::timeout, this, [this]() { pollViewportSelection(); });
	m_selSyncTimer->start();

	buildUi();
	auto* delShortcut = new QShortcut(QKeySequence::Delete, this);
	delShortcut->setContext(Qt::WidgetWithChildrenShortcut);
	QObject::connect(delShortcut, &QShortcut::activated, this, [this]() { deleteSelectedKeys(); });
	auto* bsShortcut = new QShortcut(QKeySequence(Qt::Key_Backspace), this);
	bsShortcut->setContext(Qt::WidgetWithChildrenShortcut);
	QObject::connect(bsShortcut, &QShortcut::activated, this, [this]() { deleteSelectedKeys(); });
	refreshTimeline();
	updateTimeLabel();
	updateKeyframeControls();
}

AnimationEditorPane::~AnimationEditorPane()
{
	if (m_selSyncTimer) {
		m_selSyncTimer->stop();
	}
	removeGizmo();
	stopPlayback();
	restoreRigPose();
}

void AnimationEditorPane::hideEvent(QHideEvent* event)
{
	removeGizmo();
	QWidget::hideEvent(event);
}

std::vector<std::string> AnimationEditorPane::trackJointNames() const
{
	std::vector<std::string> names;
	if (!m_boundJoints.empty()) {
		for (const BoundJoint& bj : m_boundJoints) {
			names.push_back(bj.name);
		}
	}
	else {
		names = {"RootJoint", "Neck", "Left Shoulder", "Right Shoulder", "Left Hip", "Right Hip"};
	}
	return names;
}

void AnimationEditorPane::keyPressEvent(QKeyEvent* event)
{
	const bool ctrl = (event->modifiers() & Qt::ControlModifier) != 0;
	const bool shift = (event->modifiers() & Qt::ShiftModifier) != 0;

	switch (event->key()) {
	case Qt::Key_Space:
		togglePlayPause();
		event->accept();
		return;
	case Qt::Key_Left:
		if (m_playing) {
			togglePlayPause();
		}
		if (shift) {
			jumpToAdjacentKeyframe(-1);
		}
		else {
			setPlayheadTime(std::round((m_playhead - 1.0 / 30.0) * 30.0) / 30.0);
		}
		event->accept();
		return;
	case Qt::Key_Right:
		if (m_playing) {
			togglePlayPause();
		}
		if (shift) {
			jumpToAdjacentKeyframe(1);
		}
		else {
			setPlayheadTime(std::round((m_playhead + 1.0 / 30.0) * 30.0) / 30.0);
		}
		event->accept();
		return;
	case Qt::Key_K:
		addKeyAtPlayheadForSelectedJoint();
		event->accept();
		return;
	case Qt::Key_Delete:
	case Qt::Key_Backspace:
		deleteSelectedKeys();
		event->accept();
		return;
	case Qt::Key_C:
		if (ctrl) {
			copySelectedKeys();
			event->accept();
			return;
		}
		break;
	case Qt::Key_V:
		if (ctrl) {
			pasteCopiedKeysAtPlayhead();
			event->accept();
			return;
		}
		break;
	case Qt::Key_A:
		if (ctrl) {
			selectAllKeys();
			event->accept();
			return;
		}
		break;
	case Qt::Key_R:
		if (!ctrl && !m_selectedJoint.empty()) {
			m_currentPose[m_selectedJoint] = VentusAnim::JointPose{};
			syncSlidersFromCurrentPose();
			applyPoseMapToRig(m_currentPose);
			if (m_autoKey) {
				addKeyAtPlayheadForSelectedJoint();
			}
			event->accept();
			return;
		}
		break;
	default:
		break;
	}

	QWidget::keyPressEvent(event);
}

void AnimationEditorPane::buildUi()
{
	setObjectName(QStringLiteral("AnimationEditorPane"));
	setStyleSheet(QStringLiteral(
		"QWidget#AnimationEditorPane { background-color: #f0f0f0; color: #1f2328; }"
		"QLabel { color: #1f2328; font-size: 11px; }"
		"QPushButton { background-color: #ffffff; color: #1f2328; border: 1px solid #c5c9d0; border-radius: 3px; padding: 3px 8px; font-size: 11px; }"
		"QPushButton:hover { background-color: #e8f2fc; border-color: #7ab8eb; }"
		"QPushButton:pressed { background-color: #d6e7f7; }"
		"QPushButton:checked { background-color: #0078d7; border-color: #005a9e; color: #ffffff; }"
		"QPushButton:disabled { color: #9aa0a6; background-color: #f3f3f3; border-color: #dcdde0; }"
		"QLineEdit, QDoubleSpinBox, QComboBox { background-color: #ffffff; color: #1f2328; border: 1px solid #c5c9d0; border-radius: 3px; padding: 2px 5px; font-size: 11px; }"
		"QLineEdit:focus, QDoubleSpinBox:focus, QComboBox:focus { border-color: #0078d7; }"
		"QComboBox QAbstractItemView { background-color: #ffffff; color: #1f2328; selection-background-color: #0078d7; selection-color: #ffffff; border: 1px solid #c5c9d0; }"
		"QCheckBox { color: #1f2328; font-size: 11px; spacing: 4px; }"
	));

	auto* root = new QVBoxLayout(this);
	root->setContentsMargins(6, 6, 6, 6);
	root->setSpacing(5);

	// --- Compact Light Top Transport Bar ---
	auto* topBar = new QWidget(this);
	topBar->setStyleSheet(QStringLiteral("background-color: #f7f7f7; border: 1px solid #d0d4da; border-radius: 4px;"));
	auto* topRow = new QHBoxLayout(topBar);
	topRow->setContentsMargins(6, 4, 6, 4);
	topRow->setSpacing(4);

	auto* newBtn = new QPushButton(QStringLiteral("New"), topBar);
	newBtn->setToolTip(QStringLiteral("Start a new blank animation"));
	QObject::connect(newBtn, &QPushButton::clicked, this, [this]() { newAnimation(); });
	topRow->addWidget(newBtn);

	m_nameEdit = new QLineEdit(QString::fromStdString(m_clip.name), topBar);
	m_nameEdit->setMaximumWidth(130);
	m_nameEdit->setToolTip(QStringLiteral("Animation clip name"));
	QObject::connect(m_nameEdit, &QLineEdit::textChanged, this, [this](const QString& text) {
		m_clip.name = text.trimmed().toStdString();
	});
	topRow->addWidget(m_nameEdit);

	auto* prevKeyBtn = new QPushButton(QStringLiteral("|<"), topBar);
	prevKeyBtn->setFixedWidth(26);
	prevKeyBtn->setToolTip(QStringLiteral("Previous Keyframe (Shift+Left)"));
	QObject::connect(prevKeyBtn, &QPushButton::clicked, this, [this]() {
		if (m_playing) {
			togglePlayPause();
		}
		jumpToAdjacentKeyframe(-1);
	});
	topRow->addWidget(prevKeyBtn);

	m_playBtn = new QPushButton(QStringLiteral(">"), topBar);
	m_playBtn->setFixedWidth(30);
	m_playBtn->setCheckable(true);
	m_playBtn->setToolTip(QStringLiteral("Play / Pause (Space)"));
	QObject::connect(m_playBtn, &QPushButton::clicked, this, [this]() { togglePlayPause(); });
	topRow->addWidget(m_playBtn);

	auto* nextKeyBtn = new QPushButton(QStringLiteral(">|"), topBar);
	nextKeyBtn->setFixedWidth(26);
	nextKeyBtn->setToolTip(QStringLiteral("Next Keyframe (Shift+Right)"));
	QObject::connect(nextKeyBtn, &QPushButton::clicked, this, [this]() {
		if (m_playing) {
			togglePlayPause();
		}
		jumpToAdjacentKeyframe(1);
	});
	topRow->addWidget(nextKeyBtn);

	auto* stopBtn = new QPushButton(QStringLiteral("[]"), topBar);
	stopBtn->setFixedWidth(26);
	stopBtn->setToolTip(QStringLiteral("Stop & Rewind"));
	QObject::connect(stopBtn, &QPushButton::clicked, this, [this]() { stopPlayback(); });
	topRow->addWidget(stopBtn);

	m_loopBtn = new QPushButton(QStringLiteral("Loop"), topBar);
	m_loopBtn->setCheckable(true);
	m_loopBtn->setChecked(m_clip.looped);
	m_loopBtn->setToolTip(QStringLiteral("Toggle Looping Playback"));
	QObject::connect(m_loopBtn, &QPushButton::toggled, this, [this](bool checked) { m_clip.looped = checked; });
	topRow->addWidget(m_loopBtn);

	m_timeLabel = new QLabel(topBar);
	m_timeLabel->setMinimumWidth(88);
	m_timeLabel->setAlignment(Qt::AlignCenter);
	m_timeLabel->setStyleSheet(QStringLiteral(
		"background-color: #ffffff; color: #1f2328; border: 1px solid #c5c9d0; border-radius: 9px; padding: 2px 8px; font-family: Consolas, monospace; font-size: 11px;"
	));
	topRow->addWidget(m_timeLabel);

	topRow->addSpacing(4);

	m_gizmoBtn = new QPushButton(QStringLiteral("3D Rotate"), topBar);
	m_gizmoBtn->setCheckable(true);
	m_gizmoBtn->setChecked(m_gizmoMode == 1);
	m_gizmoBtn->setToolTip(QStringLiteral("Toggle direct 3D viewport rotation rings on the selected joint"));
	QObject::connect(m_gizmoBtn, &QPushButton::toggled, this, [this](bool checked) {
		setGizmoMode(checked ? 1 : (m_gizmoMode == 1 ? 0 : m_gizmoMode));
	});
	topRow->addWidget(m_gizmoBtn);

	m_moveGizmoBtn = new QPushButton(QStringLiteral("3D Move"), topBar);
	m_moveGizmoBtn->setCheckable(true);
	m_moveGizmoBtn->setChecked(m_gizmoMode == 2);
	m_moveGizmoBtn->setToolTip(QStringLiteral("Toggle direct 3D viewport translation arrows on the selected joint"));
	QObject::connect(m_moveGizmoBtn, &QPushButton::toggled, this, [this](bool checked) {
		setGizmoMode(checked ? 2 : (m_gizmoMode == 2 ? 0 : m_gizmoMode));
	});
	topRow->addWidget(m_moveGizmoBtn);

	m_snapCombo = new QComboBox(topBar);
	m_snapCombo->setToolTip(QStringLiteral("Angle snap increment for 3D Rotate"));
	m_snapCombo->addItem(QStringLiteral("Snap: Off"), 0.0);
	m_snapCombo->addItem(QStringLiteral("5°"), 5.0);
	m_snapCombo->addItem(QStringLiteral("15°"), 15.0);
	m_snapCombo->addItem(QStringLiteral("45°"), 45.0);
	m_snapCombo->addItem(QStringLiteral("90°"), 90.0);
	QObject::connect(m_snapCombo, qOverload<int>(&QComboBox::currentIndexChanged), this, [this](int idx) {
		m_angleSnapDeg = m_snapCombo->itemData(idx).toDouble();
	});
	topRow->addWidget(m_snapCombo);

	auto* selectRigBtn = new QPushButton(QStringLiteral("Select Rig"), topBar);
	selectRigBtn->setToolTip(QStringLiteral("Bind to the currently selected R6 character model"));
	QObject::connect(selectRigBtn, &QPushButton::clicked, this, [this]() { bindSelectedRig(); });
	topRow->addWidget(selectRigBtn);

	auto* insertRigBtn = new QPushButton(QStringLiteral("Insert R6 Rig"), topBar);
	insertRigBtn->setToolTip(QStringLiteral("Spawn a ready-to-animate R6 Dummy with HumanoidRootPart in Workspace"));
	QObject::connect(insertRigBtn, &QPushButton::clicked, this, [this]() { insertDummyR6Rig(); });
	topRow->addWidget(insertRigBtn);

	m_rigLabel = new QLabel(QStringLiteral("Rig: (None)"), topBar);
	m_rigLabel->setStyleSheet(QStringLiteral("font-weight: bold; color: #0078d7; border: none; background: transparent; padding-left: 4px;"));
	topRow->addWidget(m_rigLabel);

	topRow->addStretch();

	m_autoKeyCheck = new QCheckBox(QStringLiteral("Auto-Key"), topBar);
	m_autoKeyCheck->setChecked(m_autoKey);
	m_autoKeyCheck->setStyleSheet(QStringLiteral("border: none; background: transparent;"));
	m_autoKeyCheck->setToolTip(QStringLiteral("Automatically create/update a keyframe after rotating a joint in 3D"));
	QObject::connect(m_autoKeyCheck, &QCheckBox::toggled, this, [this](bool checked) { m_autoKey = checked; });
	topRow->addWidget(m_autoKeyCheck);

	auto* lenLbl = new QLabel(QStringLiteral("Len:"), topBar);
	lenLbl->setStyleSheet(QStringLiteral("color: #5c6370; border: none; background: transparent;"));
	topRow->addWidget(lenLbl);

	m_durationSpin = new QDoubleSpinBox(topBar);
	m_durationSpin->setRange(0.1, 60.0);
	m_durationSpin->setSingleStep(0.25);
	m_durationSpin->setDecimals(2);
	m_durationSpin->setSuffix(QStringLiteral("s"));
	m_durationSpin->setValue(m_clip.duration);
	QObject::connect(m_durationSpin, qOverload<double>(&QDoubleSpinBox::valueChanged), this, [this](double v) {
		m_clip.duration = std::max(0.1, v);
		if (m_playhead > m_clip.duration) {
			setPlayheadTime(m_clip.duration);
		}
		refreshTimeline();
		updateTimeLabel();
	});
	topRow->addWidget(m_durationSpin);

	auto* openBtn = new QPushButton(QStringLiteral("Open"), topBar);
	openBtn->setToolTip(QStringLiteral("Open .vanim project"));
	QObject::connect(openBtn, &QPushButton::clicked, this, [this]() { openVanim(); });
	topRow->addWidget(openBtn);

	auto* saveBtn = new QPushButton(QStringLiteral("Save"), topBar);
	saveBtn->setToolTip(QStringLiteral("Save .vanim project"));
	QObject::connect(saveBtn, &QPushButton::clicked, this, [this]() { saveVanim(); });
	topRow->addWidget(saveBtn);

	auto* exportBtn = new QPushButton(QStringLiteral("Export .rbxm"), topBar);
	QObject::connect(exportBtn, &QPushButton::clicked, this, [this]() { exportRbxm(false); });
	topRow->addWidget(exportBtn);

	auto* saveLocalBtn = new QPushButton(QStringLiteral("Save content/"), topBar);
	QObject::connect(saveLocalBtn, &QPushButton::clicked, this, [this]() { exportRbxm(true); });
	topRow->addWidget(saveLocalBtn);

	auto* publishBtn = new QPushButton(QStringLiteral("Publish"), topBar);
	publishBtn->setToolTip(QStringLiteral("Publish to Ventus Portal (Asset ID)"));
	publishBtn->setStyleSheet(QStringLiteral(
		"QPushButton { background-color: #0078d7; border: 1px solid #005a9e; color: #ffffff; font-weight: bold; padding: 3px 10px; }"
		"QPushButton:hover { background-color: #1084e3; }"
	));
	QObject::connect(publishBtn, &QPushButton::clicked, this, [this]() { publishToPortal(); });
	topRow->addWidget(publishBtn);

	root->addWidget(topBar);

	// --- Keyframe Action Bar + Full-Width Per-Joint Dope Sheet Timeline ---
	auto* kfBar = new QHBoxLayout();
	kfBar->setSpacing(4);

	m_jointLabel = new QLabel(QStringLiteral("Track: Torso (RootJoint)"), this);
	m_jointLabel->setStyleSheet(QStringLiteral("font-weight: bold; color: #0078d7; padding-right: 6px;"));
	kfBar->addWidget(m_jointLabel);

	m_poseReadout = new QLabel(QStringLiteral("Rot: 0°, 0°, 0°"), this);
	m_poseReadout->setStyleSheet(QStringLiteral(
		"background-color: #ffffff; color: #495057; border: 1px solid #d0d4da; border-radius: 3px; padding: 2px 6px; font-family: Consolas, monospace; font-size: 10px;"
	));
	kfBar->addWidget(m_poseReadout);

	kfBar->addSpacing(6);

	auto* resetJointBtn = new QPushButton(QStringLiteral("Reset Joint"), this);
	QObject::connect(resetJointBtn, &QPushButton::clicked, this, [this]() {
		if (m_selectedJoint.empty()) {
			return;
		}
		m_currentPose[m_selectedJoint] = VentusAnim::JointPose{};
		syncSlidersFromCurrentPose();
		applyPoseMapToRig(m_currentPose);
		if (m_autoKey) {
			addKeyAtPlayheadForSelectedJoint();
		}
	});
	kfBar->addWidget(resetJointBtn);

	auto* resetAllBtn = new QPushButton(QStringLiteral("Reset All"), this);
	QObject::connect(resetAllBtn, &QPushButton::clicked, this, [this]() {
		m_currentPose.clear();
		syncSlidersFromCurrentPose();
		applyPoseMapToRig(m_currentPose);
	});
	kfBar->addWidget(resetAllBtn);

	kfBar->addSpacing(8);

	auto* addKeyBtn = new QPushButton(QStringLiteral("+ Key Joint"), this);
	QObject::connect(addKeyBtn, &QPushButton::clicked, this, [this]() { addKeyAtPlayheadForSelectedJoint(); });
	kfBar->addWidget(addKeyBtn);

	auto* addAllKeyBtn = new QPushButton(QStringLiteral("+ Key All"), this);
	QObject::connect(addAllKeyBtn, &QPushButton::clicked, this, [this]() { addKeyAtPlayheadForAllJoints(); });
	kfBar->addWidget(addAllKeyBtn);

	m_deleteKeyBtn = new QPushButton(QStringLiteral("Delete"), this);
	QObject::connect(m_deleteKeyBtn, &QPushButton::clicked, this, [this]() { deleteSelectedKeys(); });
	kfBar->addWidget(m_deleteKeyBtn);

	m_copyKeyBtn = new QPushButton(QStringLiteral("Copy"), this);
	QObject::connect(m_copyKeyBtn, &QPushButton::clicked, this, [this]() { copySelectedKeys(); });
	kfBar->addWidget(m_copyKeyBtn);

	m_pasteKeyBtn = new QPushButton(QStringLiteral("Paste"), this);
	QObject::connect(m_pasteKeyBtn, &QPushButton::clicked, this, [this]() { pasteCopiedKeysAtPlayhead(); });
	kfBar->addWidget(m_pasteKeyBtn);

	kfBar->addWidget(new QLabel(QStringLiteral("Interp:"), this));
	m_interpCombo = new QComboBox(this);
	m_interpCombo->addItem(QStringLiteral("Linear"));
	m_interpCombo->addItem(QStringLiteral("Constant (Snap)"));
	QObject::connect(m_interpCombo, qOverload<int>(&QComboBox::currentIndexChanged), this, [this](int idx) {
		onInterpChanged(idx);
	});
	kfBar->addWidget(m_interpCombo);
	kfBar->addStretch();
	root->addLayout(kfBar);

	m_timeline = new TimelineWidget(this);
	m_timeline->onScrub = [this](double t) {
		if (m_playing) {
			togglePlayPause();
		}
		setPlayheadTime(t);
	};
	m_timeline->onSelectTrack = [this](const std::string& jname) { selectJoint(jname); };
	m_timeline->onSelectionChanged = [this](const std::set<SelectedKeyRef>& sel, bool movePlayhead) {
		if (m_playing) {
			togglePlayPause();
		}
		m_selectedKeys = sel;
		if (movePlayhead && m_selectedKeys.size() == 1) {
			const auto& k = *m_selectedKeys.begin();
			m_selectedJoint = k.joint;
			if (m_jointLabel) {
				m_jointLabel->setText(QStringLiteral("Track: %1 (%2)")
										  .arg(jointNameToDisplayName(m_selectedJoint), QString::fromStdString(m_selectedJoint)));
			}
			m_playhead = k.time;
			applyCurrentTimeToRig();
			updateTimeLabel();
		}
		refreshTimeline();
		updateKeyframeControls();
	};
	m_timeline->onDragSelectedKeys = [this](double delta) { moveSelectedKeysByDelta(delta); };
	root->addWidget(m_timeline, 1);
}

std::shared_ptr<RBX::DataModel> AnimationEditorPane::activeDataModel() const
{
	CMainFrame* frame = theApp.mainFrame();
	if (!frame) {
		return {};
	}
	View* view = frame->activeView();
	if (!view) {
		return {};
	}
	CRobloxDoc* doc = dynamic_cast<CRobloxDoc*>(view->document());
	return doc ? doc->dataModel() : std::shared_ptr<RBX::DataModel>();
}

void AnimationEditorPane::selectJoint(const std::string& jointName)
{
	if (jointName.empty() || jointName == m_selectedJoint) {
		return;
	}
	m_selectedJoint = jointName;
	if (m_jointLabel) {
		m_jointLabel->setText(QStringLiteral("Track: %1 (%2)")
								  .arg(jointNameToDisplayName(m_selectedJoint), QString::fromStdString(m_selectedJoint)));
	}
	syncSlidersFromCurrentPose();
	refreshTimeline();
}

void AnimationEditorPane::pollViewportSelection()
{
	if (!isVisible() || m_playing) {
		return;
	}
	auto dm = m_boundDataModel.lock();
	auto rig = m_boundRig.lock();
	if (!dm || !rig) {
		return;
	}
	std::string matchedJoint;
	bool externalToolActive = false;
	{
		RBX::DataModel::Lock lock(dm);
		if (m_gizmoMode != 0) {
			if (RBX::Workspace* ws = dm->getWorkspace()) {
				RBX::MouseCommand* cmd = ws->getCurrentMouseCommand();
				if (cmd && cmd->getName() != animJointRotateCmdName()) {
					externalToolActive = true;
				}
			}
		}
		RBX::Selection* sel = dm->find<RBX::Selection>();
		if (sel && sel->size() == 1) {
			RBX::Instance* inst = sel->front().get();
			if (inst && inst->isDescendentOf(rig.get())) {
				if (auto* j = dynamic_cast<RBX::AutoJoint*>(inst)) {
					matchedJoint = j->getName();
				}
				else if (auto* p = dynamic_cast<RBX::PartInstance*>(inst)) {
					matchedJoint = partNameToJointName(p->getName());
				}
			}
		}
	}
	if (externalToolActive) {
		m_gizmoMode = 0;
		if (m_gizmoBtn) {
			m_gizmoBtn->blockSignals(true);
			m_gizmoBtn->setChecked(false);
			m_gizmoBtn->blockSignals(false);
		}
		if (m_moveGizmoBtn) {
			m_moveGizmoBtn->blockSignals(true);
			m_moveGizmoBtn->setChecked(false);
			m_moveGizmoBtn->blockSignals(false);
		}
	}
	if (!matchedJoint.empty() && matchedJoint != m_selectedJoint) {
		selectJoint(matchedJoint);
	}
}

void AnimationEditorPane::bindSelectedRig()
{
	std::shared_ptr<RBX::DataModel> dm = activeDataModel();
	if (!dm) {
		QMessageBox::information(this, QStringLiteral("Animation Editor"), QStringLiteral("Open a Place first."));
		return;
	}

	std::shared_ptr<RBX::ModelInstance> targetModel;
	{
		RBX::DataModel::Lock lock(dm);
		RBX::Selection* sel = dm->find<RBX::Selection>();
		if (sel) {
			for (const auto& inst : *sel) {
				RBX::Instance* cur = inst.get();
				while (cur) {
					if (auto* model = dynamic_cast<RBX::ModelInstance*>(cur)) {
						if (model->findFirstChildByName("Torso") != nullptr) {
							targetModel = RBX::shared_from(model);
							break;
						}
					}
					cur = cur->getParent();
				}
				if (targetModel) {
					break;
				}
			}
		}
	}

	if (!targetModel) {
		QMessageBox::information(
			this,
			QStringLiteral("Animation Editor"),
			QStringLiteral("Select an R6 Character Model (containing a Torso & joints) in the viewport or Explorer, or click 'Insert R6 Rig'.")
		);
		return;
	}

	bindModelAsRig(dm, targetModel);
}

void AnimationEditorPane::insertDummyR6Rig()
{
	std::shared_ptr<RBX::DataModel> dm = activeDataModel();
	if (!dm) {
		QMessageBox::information(this, QStringLiteral("Animation Editor"), QStringLiteral("Open a Place first."));
		return;
	}

	std::shared_ptr<RBX::ModelInstance> model;
	{
		RBX::DataModel::Lock lock(dm);
		RBX::Workspace* ws = dm->getWorkspace();
		if (!ws) {
			return;
		}

		model = RBX::Creatable<RBX::Instance>::create<RBX::ModelInstance>();
		model->setName("R6Rig");

		auto makePart = [&](const char* name, const G3D::Vector3& size, const G3D::Vector3& pos, RBX::BrickColor color, bool anchored) {
			auto part = RBX::Creatable<RBX::Instance>::create<RBX::PartInstance>();
			part->setName(name);
			part->setPartSizeXml(size);
			part->setCoordinateFrame(G3D::CoordinateFrame(pos));
			part->setColor(color);
			part->setAnchored(anchored);
			// Smooth all 6 faces so limbs never auto-weld to the Baseplate or each other
			for (int f = 0; f < 6; ++f) {
				part->getPrimitive()->setSurfaceType(static_cast<RBX::NormalId>(f), RBX::NO_SURFACE);
			}
			part->setParent(model.get());
			return part;
		};

		// Spawn slightly above baseplate (feet at y=2.0) so legs never weld to the floor
		auto hrp = makePart("HumanoidRootPart", G3D::Vector3(2.0f, 2.0f, 1.0f), G3D::Vector3(0.0f, 5.0f, 0.0f), RBX::BrickColor(1), true);
		hrp->setTransparency(1.0f);
		hrp->setCanCollide(false);
		hrp->setPartLocked(true);

		auto head = makePart("Head", G3D::Vector3(2.0f, 1.0f, 1.0f), G3D::Vector3(0.0f, 6.5f, 0.0f), RBX::BrickColor(24), false);
		auto face = RBX::Creatable<RBX::Instance>::create<RBX::Decal>();
		face->setName("face");
		face->setFace(RBX::NORM_Z_NEG);
		face->setTexture(RBX::TextureId("rbxasset://textures/face.png"));
		face->setShiny(20.0f);
		face->setSpecular(0.0f);
		face->setParent(head.get());
		makePart("Torso", G3D::Vector3(2.0f, 2.0f, 1.0f), G3D::Vector3(0.0f, 5.0f, 0.0f), RBX::BrickColor(23), false);
		makePart("Left Arm", G3D::Vector3(1.0f, 2.0f, 1.0f), G3D::Vector3(-1.5f, 5.0f, 0.0f), RBX::BrickColor(24), false);
		makePart("Right Arm", G3D::Vector3(1.0f, 2.0f, 1.0f), G3D::Vector3(1.5f, 5.0f, 0.0f), RBX::BrickColor(24), false);
		makePart("Left Leg", G3D::Vector3(1.0f, 2.0f, 1.0f), G3D::Vector3(-0.5f, 3.0f, 0.0f), RBX::BrickColor(119), false);
		makePart("Right Leg", G3D::Vector3(1.0f, 2.0f, 1.0f), G3D::Vector3(0.5f, 3.0f, 0.0f), RBX::BrickColor(119), false);

		model->setPrimaryPart(hrp.get());

		auto hum = RBX::Creatable<RBX::Instance>::create<RBX::Humanoid>();
		hum->setParent(model.get());

		model->setParent(ws);
		hum->buildJoints();
		ws->raiseDrawChanged();
	}

	bindModelAsRig(dm, model);
}

void AnimationEditorPane::bindModelAsRig(
	const std::shared_ptr<RBX::DataModel>& dm, const std::shared_ptr<RBX::ModelInstance>& model
)
{
	stopPlayback();
	restoreRigPose();

	m_boundDataModel = dm;
	m_boundRig = model;
	m_boundJoints.clear();

	{
		RBX::DataModel::Lock lock(dm);
		if (auto* hum = model->findFirstChildOfType<RBX::Humanoid>()) {
			auto* torso = dynamic_cast<RBX::PartInstance*>(model->findFirstChildByName("Torso"));
			auto* hrp = dynamic_cast<RBX::PartInstance*>(model->findFirstChildByName("HumanoidRootPart"));
			if (torso && (!torso->findFirstChildByName("Right Shoulder") || (hrp && !hrp->findFirstChildByName("RootJoint")))) {
				hum->buildJoints();
			}
		}

		std::vector<std::shared_ptr<RBX::AutoJoint>> found;
		model->visitDescendents([&found](const std::shared_ptr<RBX::Instance>& inst) {
			if (auto joint = std::dynamic_pointer_cast<RBX::AutoJoint>(inst)) {
				found.push_back(joint);
			}
		});

		// Sort standard R6 joints with RootJoint (Torso) at top
		auto rank = [](const std::string& n) -> int {
			if (n == "RootJoint") return 0;
			if (n == "Neck") return 1;
			if (n == "Left Shoulder") return 2;
			if (n == "Right Shoulder") return 3;
			if (n == "Left Hip") return 4;
			if (n == "Right Hip") return 5;
			return 10;
		};
		std::sort(found.begin(), found.end(), [&](const auto& a, const auto& b) {
			int ra = rank(a->getName()), rb = rank(b->getName());
			return (ra != rb) ? (ra < rb) : (a->getName() < b->getName());
		});

		for (const auto& j : found) {
			BoundJoint bj;
			bj.name = j->getName();
			bj.joint = j;
			bj.baseC0 = j->getC0();
			if (auto* m = dynamic_cast<RBX::Motor*>(j.get())) {
				bj.isMotor = true;
				bj.origMaxVelocity = m->getMaxVelocity();
				m->setMaxVelocity(0.0f);
				m->setCurrentAngle(0.0f);
			}
			m_boundJoints.push_back(std::move(bj));
		}

		m_rigLabel->setText(QStringLiteral("Rig: %1 (%2 joints)")
								.arg(QString::fromStdString(model->getName()))
								.arg(m_boundJoints.size()));
	}

	if (!m_boundJoints.empty()) {
		m_selectedJoint = m_boundJoints.front().name;
		if (m_jointLabel) {
			m_jointLabel->setText(QStringLiteral("Track: %1 (%2)")
									  .arg(jointNameToDisplayName(m_selectedJoint), QString::fromStdString(m_selectedJoint)));
		}
	}
	refreshTimeline();
	applyCurrentTimeToRig();
	if (m_gizmoMode != 0) {
		installGizmo();
	}
}

void AnimationEditorPane::restoreRigPose()
{
	auto dm = m_boundDataModel.lock();
	if (!dm || m_boundJoints.empty()) {
		return;
	}
	RBX::DataModel::Lock lock(dm);
	for (const BoundJoint& bj : m_boundJoints) {
		if (auto j = bj.joint.lock()) {
			j->setC0(bj.baseC0);
			if (bj.isMotor) {
				if (auto* m = dynamic_cast<RBX::Motor*>(j.get())) {
					m->setMaxVelocity(bj.origMaxVelocity);
				}
			}
			applyJointTargetCFrame(j.get(), j->getPart0(), j->getPart1(), bj.baseC0);
		}
	}
	if (auto* ws = dm->getWorkspace()) {
		ws->raiseDrawChanged();
	}
}

void AnimationEditorPane::applyPoseMapToRig(const std::map<std::string, VentusAnim::JointPose>& poses)
{
	auto dm = m_boundDataModel.lock();
	if (!dm || m_boundJoints.empty()) {
		return;
	}
	RBX::DataModel::Lock lock(dm);
	for (const BoundJoint& bj : m_boundJoints) {
		auto j = bj.joint.lock();
		if (!j) {
			continue;
		}
		VentusAnim::JointPose p;
		auto it = poses.find(bj.name);
		if (it != poses.end()) {
			p = it->second;
		}
		G3D::CoordinateFrame offset(
			G3D::Matrix3::fromEulerAnglesXYZ(
				static_cast<float>(p.rx * kDegToRad),
				static_cast<float>(p.ry * kDegToRad),
				static_cast<float>(p.rz * kDegToRad)
			),
			G3D::Vector3(static_cast<float>(p.px), static_cast<float>(p.py), static_cast<float>(p.pz))
		);
		G3D::CoordinateFrame newC0 = bj.baseC0 * offset;
		j->setC0(newC0);

		// Directly update Part1's CFrame in Studio edit mode so RootJoint/Hip/Neck/Shoulder all update immediately
		// even when physics is paused or legs were touching another part.
		applyJointTargetCFrame(j.get(), j->getPart0(), j->getPart1(), newC0);
	}
	if (auto* ws = dm->getWorkspace()) {
		ws->raiseDrawChanged();
	}
}

void AnimationEditorPane::applyCurrentTimeToRig()
{
	m_currentPose.clear();
	for (const std::string& jname : trackJointNames()) {
		m_currentPose[jname] = m_clip.evaluate(m_playhead, jname);
	}
	applyPoseMapToRig(m_currentPose);
	syncSlidersFromCurrentPose();
}

void AnimationEditorPane::syncSlidersFromCurrentPose()
{
	if (!m_poseReadout) {
		return;
	}
	VentusAnim::JointPose p;
	auto it = m_currentPose.find(m_selectedJoint);
	if (it != m_currentPose.end()) {
		p = it->second;
	}
	m_poseReadout->setText(QStringLiteral("Rot: %1°, %2°, %3° | Pos: %4, %5, %6")
							   .arg(p.rx, 0, 'f', 1)
							   .arg(p.ry, 0, 'f', 1)
							   .arg(p.rz, 0, 'f', 1)
							   .arg(p.px, 0, 'f', 2)
							   .arg(p.py, 0, 'f', 2)
							   .arg(p.pz, 0, 'f', 2));
}

bool AnimationEditorPane::queryActiveJointPivot(
	G3D::CoordinateFrame& outPivotCF, G3D::Matrix3& outJointBasis, std::string& outJointName
) const
{
	auto dm = m_boundDataModel.lock();
	if (!dm || m_selectedJoint.empty()) {
		return false;
	}
	for (const BoundJoint& bj : m_boundJoints) {
		if (bj.name != m_selectedJoint) {
			continue;
		}
		auto j = bj.joint.lock();
		if (!j) {
			return false;
		}
		RBX::PartInstance* p0 = j->getPart0();
		if (!p0) {
			return false;
		}
		outPivotCF = p0->getCoordinateFrame() * j->getC0();
		outJointBasis = (p0->getCoordinateFrame() * bj.baseC0).rotation;
		outJointName = bj.name;
		return true;
	}
	return false;
}

void AnimationEditorPane::installGizmo()
{
	auto dm = m_boundDataModel.lock();
	if (!dm || m_gizmoMode == 0) {
		return;
	}
	RBX::DataModel::Lock lock(dm);
	RBX::Workspace* ws = dm->getWorkspace();
	if (!ws) {
		return;
	}
	if (ws->getCurrentMouseCommand() && ws->getCurrentMouseCommand()->getName() == animJointRotateCmdName()) {
		ws->raiseDrawChanged();
		return;
	}

	AnimJointRotateCommand::Callbacks cb;
	cb.queryPivot = [this](G3D::CoordinateFrame& p, G3D::Matrix3& b, std::string& n) {
		return queryActiveJointPivot(p, b, n);
	};
	cb.getPose = [this](const std::string& jn) {
		auto it = m_currentPose.find(jn);
		return (it != m_currentPose.end()) ? it->second : VentusAnim::JointPose{};
	};
	cb.setPose = [this](const std::string& jn, double rx, double ry, double rz, double px, double py, double pz, bool commitKey) {
		onGizmoPoseChanged(jn, rx, ry, rz, px, py, pz, commitKey);
	};
	cb.selectJoint = [this](const std::string& jn) { selectJoint(jn); };
	cb.getRig = [this]() -> RBX::ModelInstance* {
		auto rig = m_boundRig.lock();
		return rig.get();
	};
	cb.getAngleSnap = [this]() -> double { return m_angleSnapDeg; };
	cb.getMode = [this]() -> int { return m_gizmoMode; };
	ws->setMouseCommand(new AnimJointRotateCommand(ws, std::move(cb)));
	ws->raiseDrawChanged();
}

void AnimationEditorPane::removeGizmo()
{
	auto dm = m_boundDataModel.lock();
	if (!dm) {
		return;
	}
	RBX::DataModel::Lock lock(dm);
	RBX::Workspace* ws = dm->getWorkspace();
	if (!ws) {
		return;
	}
	if (ws->getCurrentMouseCommand() && ws->getCurrentMouseCommand()->getName() == animJointRotateCmdName()) {
		ws->setDefaultMouseCommand();
		ws->raiseDrawChanged();
	}
}

void AnimationEditorPane::setGizmoMode(int mode)
{
	m_gizmoMode = mode;
	if (m_gizmoBtn) {
		m_gizmoBtn->blockSignals(true);
		m_gizmoBtn->setChecked(m_gizmoMode == 1);
		m_gizmoBtn->blockSignals(false);
	}
	if (m_moveGizmoBtn) {
		m_moveGizmoBtn->blockSignals(true);
		m_moveGizmoBtn->setChecked(m_gizmoMode == 2);
		m_moveGizmoBtn->blockSignals(false);
	}
	if (m_gizmoMode != 0) {
		installGizmo();
	}
	else {
		removeGizmo();
	}
}

void AnimationEditorPane::onGizmoPoseChanged(
	const std::string& jointName, double rx, double ry, double rz, double px, double py, double pz, bool commitKey
)
{
	if (jointName.empty()) {
		return;
	}
	m_selectedJoint = jointName;
	VentusAnim::JointPose p = m_currentPose[jointName];
	p.rx = rx;
	p.ry = ry;
	p.rz = rz;
	p.px = px;
	p.py = py;
	p.pz = pz;
	m_currentPose[jointName] = p;
	syncSlidersFromCurrentPose();
	applyPoseMapToRig(m_currentPose);

	if (commitKey && m_autoKey) {
		VentusAnim::InterpMode mode =
			(m_interpCombo && m_interpCombo->currentIndex() == 1)
				? VentusAnim::InterpMode::Constant
				: VentusAnim::InterpMode::Linear;
		m_clip.setJointKey(m_playhead, jointName, p, mode);
		m_selectedKeys.clear();
		int idx = m_clip.findKeyframeNear(m_playhead, 0.015);
		if (idx >= 0) {
			m_selectedKeys.insert(SelectedKeyRef{jointName, m_clip.keyframes[idx].time});
		}
		refreshTimeline();
		updateKeyframeControls();
	}
}

void AnimationEditorPane::newAnimation()
{
	if (!m_clip.keyframes.empty()) {
		auto reply = QMessageBox::question(
			this,
			QStringLiteral("New Animation"),
			QStringLiteral("Discard current keyframes and start a new blank animation?"),
			QMessageBox::Yes | QMessageBox::No,
			QMessageBox::No
		);
		if (reply != QMessageBox::Yes) {
			return;
		}
	}
	stopPlayback();
	m_clip = VentusAnim::AnimationClip{};
	m_clip.name = "NewAnimation";
	m_clip.duration = 2.0;
	m_clip.fps = 30;
	m_clip.looped = true;
	m_selectedKeys.clear();
	m_copiedKeys.clear();
	m_currentPose.clear();
	if (m_nameEdit) {
		m_nameEdit->setText(QString::fromStdString(m_clip.name));
	}
	if (m_durationSpin) {
		m_durationSpin->setValue(m_clip.duration);
	}
	if (m_loopBtn) {
		m_loopBtn->setChecked(m_clip.looped);
	}
	setPlayheadTime(0.0);
	refreshTimeline();
	updateKeyframeControls();
}

void AnimationEditorPane::addKeyAtPlayheadForSelectedJoint()
{
	if (m_selectedJoint.empty()) {
		return;
	}
	VentusAnim::InterpMode mode =
		(m_interpCombo->currentIndex() == 1) ? VentusAnim::InterpMode::Constant : VentusAnim::InterpMode::Linear;
	m_clip.setJointKey(m_playhead, m_selectedJoint, m_currentPose[m_selectedJoint], mode);
	m_selectedKeys.clear();
	int idx = m_clip.findKeyframeNear(m_playhead, 0.015);
	if (idx >= 0) {
		m_selectedKeys.insert(SelectedKeyRef{m_selectedJoint, m_clip.keyframes[idx].time});
	}
	refreshTimeline();
	updateKeyframeControls();
}

void AnimationEditorPane::addKeyAtPlayheadForAllJoints()
{
	VentusAnim::InterpMode mode =
		(m_interpCombo->currentIndex() == 1) ? VentusAnim::InterpMode::Constant : VentusAnim::InterpMode::Linear;
	m_selectedKeys.clear();
	for (const std::string& jname : trackJointNames()) {
		m_clip.setJointKey(m_playhead, jname, m_currentPose[jname], mode);
		int idx = m_clip.findKeyframeNear(m_playhead, 0.015);
		if (idx >= 0) {
			m_selectedKeys.insert(SelectedKeyRef{jname, m_clip.keyframes[idx].time});
		}
	}
	refreshTimeline();
	updateKeyframeControls();
}

void AnimationEditorPane::deleteSelectedKeys()
{
	if (m_selectedKeys.empty()) {
		return;
	}
	for (const SelectedKeyRef& ref : m_selectedKeys) {
		for (auto& kf : m_clip.keyframes) {
			if (std::fabs(kf.time - ref.time) <= 0.02) {
				kf.poses.erase(ref.joint);
			}
		}
	}
	m_clip.pruneEmptyKeyframes();
	m_selectedKeys.clear();
	refreshTimeline();
	applyCurrentTimeToRig();
	updateKeyframeControls();
}

void AnimationEditorPane::copySelectedKeys()
{
	if (m_selectedKeys.empty()) {
		return;
	}
	double minTime = 1e9;
	for (const SelectedKeyRef& ref : m_selectedKeys) {
		minTime = std::min(minTime, ref.time);
	}
	m_copiedKeys.clear();
	for (const SelectedKeyRef& ref : m_selectedKeys) {
		int idx = m_clip.findKeyframeNear(ref.time, 0.005);
		if (idx >= 0 && m_clip.hasJointKeyAt(idx, ref.joint)) {
			CopiedKeyEntry e;
			e.joint = ref.joint;
			e.relTime = m_clip.keyframes[idx].time - minTime;
			e.interp = m_clip.keyframes[idx].interp;
			e.pose = m_clip.keyframes[idx].poses.at(ref.joint);
			m_copiedKeys.push_back(std::move(e));
		}
	}
	updateKeyframeControls();
}

void AnimationEditorPane::pasteCopiedKeysAtPlayhead()
{
	if (m_copiedKeys.empty()) {
		return;
	}
	m_selectedKeys.clear();
	for (const CopiedKeyEntry& e : m_copiedKeys) {
		double t = std::clamp(std::round((m_playhead + e.relTime) * 30.0) / 30.0, 0.0, m_clip.duration);
		m_clip.setJointKey(t, e.joint, e.pose, e.interp);
		int idx = m_clip.findKeyframeNear(t, 0.015);
		if (idx >= 0) {
			m_selectedKeys.insert(SelectedKeyRef{e.joint, m_clip.keyframes[idx].time});
		}
	}
	refreshTimeline();
	applyCurrentTimeToRig();
	updateKeyframeControls();
}

void AnimationEditorPane::selectAllKeys()
{
	m_selectedKeys.clear();
	for (const auto& kf : m_clip.keyframes) {
		for (const auto& [jname, _] : kf.poses) {
			m_selectedKeys.insert(SelectedKeyRef{jname, kf.time});
		}
	}
	refreshTimeline();
	updateKeyframeControls();
}

void AnimationEditorPane::onInterpChanged(int index)
{
	if (m_selectedKeys.empty()) {
		return;
	}
	VentusAnim::InterpMode mode =
		(index == 1) ? VentusAnim::InterpMode::Constant : VentusAnim::InterpMode::Linear;
	for (const SelectedKeyRef& ref : m_selectedKeys) {
		int idx = m_clip.findKeyframeNear(ref.time, 0.005);
		if (idx >= 0) {
			m_clip.keyframes[idx].interp = mode;
		}
	}
	refreshTimeline();
	applyCurrentTimeToRig();
	if (m_gizmoMode != 0) {
		installGizmo();
	}
}

void AnimationEditorPane::moveSelectedKeysByDelta(double deltaTime)
{
	if (m_selectedKeys.empty() || std::fabs(deltaTime) < 1e-5) {
		return;
	}
	// Clamp delta so no selected key leaves [0, duration]
	double minT = 1e9, maxT = -1e9;
	for (const SelectedKeyRef& ref : m_selectedKeys) {
		minT = std::min(minT, ref.time);
		maxT = std::max(maxT, ref.time);
	}
	if (minT + deltaTime < 0.0) {
		deltaTime = -minT;
	}
	if (maxT + deltaTime > m_clip.duration) {
		deltaTime = m_clip.duration - maxT;
	}
	if (std::fabs(deltaTime) < 1e-5) {
		return;
	}

	// Extract moving keys, erase from old timestamps, re-insert at shifted timestamps
	struct MovingKey
	{
		std::string joint;
		double newTime;
		VentusAnim::InterpMode interp;
		VentusAnim::JointPose pose;
	};
	std::vector<MovingKey> moving;
	for (const SelectedKeyRef& ref : m_selectedKeys) {
		int idx = m_clip.findKeyframeNear(ref.time, 0.005);
		if (idx >= 0 && m_clip.hasJointKeyAt(idx, ref.joint)) {
			MovingKey mk;
			mk.joint = ref.joint;
			mk.newTime = std::clamp(std::round((m_clip.keyframes[idx].time + deltaTime) * 30.0) / 30.0, 0.0, m_clip.duration);
			mk.interp = m_clip.keyframes[idx].interp;
			mk.pose = m_clip.keyframes[idx].poses.at(ref.joint);
			moving.push_back(std::move(mk));
			m_clip.keyframes[idx].poses.erase(ref.joint);
		}
	}
	m_clip.pruneEmptyKeyframes();

	m_selectedKeys.clear();
	for (const MovingKey& mk : moving) {
		m_clip.setJointKey(mk.newTime, mk.joint, mk.pose, mk.interp);
		int idx = m_clip.findKeyframeNear(mk.newTime, 0.015);
		if (idx >= 0) {
			m_selectedKeys.insert(SelectedKeyRef{mk.joint, m_clip.keyframes[idx].time});
		}
	}
	if (!moving.empty()) {
		m_playhead = moving.front().newTime;
	}
	refreshTimeline();
	applyCurrentTimeToRig();
	updateTimeLabel();
}

void AnimationEditorPane::setPlayheadTime(double t)
{
	m_playhead = std::clamp(t, 0.0, m_clip.duration);
	refreshTimeline();
	applyCurrentTimeToRig();
	updateTimeLabel();
}

void AnimationEditorPane::jumpToAdjacentKeyframe(int dir)
{
	if (m_clip.keyframes.empty()) {
		return;
	}
	if (dir < 0) {
		for (int i = static_cast<int>(m_clip.keyframes.size()) - 1; i >= 0; --i) {
			if (m_clip.keyframes[i].time < m_playhead - 0.005) {
				setPlayheadTime(m_clip.keyframes[i].time);
				return;
			}
		}
		setPlayheadTime(0.0);
	}
	else {
		for (int i = 0; i < static_cast<int>(m_clip.keyframes.size()); ++i) {
			if (m_clip.keyframes[i].time > m_playhead + 0.005) {
				setPlayheadTime(m_clip.keyframes[i].time);
				return;
			}
		}
		setPlayheadTime(m_clip.duration);
	}
}

void AnimationEditorPane::togglePlayPause()
{
	if (m_playing) {
		m_playing = false;
		m_playTimer->stop();
		m_playBtn->setChecked(false);
		m_playBtn->setText(QStringLiteral(">"));
		return;
	}
	if (m_playhead >= m_clip.duration) {
		m_playhead = 0.0;
	}
	m_playing = true;
	m_elapsed.start();
	m_playTimer->start();
	m_playBtn->setChecked(true);
	m_playBtn->setText(QStringLiteral("||"));
}

void AnimationEditorPane::stopPlayback()
{
	m_playing = false;
	if (m_playTimer) {
		m_playTimer->stop();
	}
	if (m_playBtn) {
		m_playBtn->setChecked(false);
		m_playBtn->setText(QStringLiteral(">"));
	}
	m_playhead = 0.0;
	refreshTimeline();
	applyCurrentTimeToRig();
	updateTimeLabel();
}

void AnimationEditorPane::onPlaybackTick()
{
	if (!m_playing) {
		return;
	}
	double dt = m_elapsed.restart() / 1000.0;
	m_playhead += dt;
	if (m_playhead > m_clip.duration) {
		if (m_clip.looped) {
			m_playhead = std::fmod(m_playhead, m_clip.duration);
		}
		else {
			m_playhead = m_clip.duration;
			togglePlayPause();
		}
	}
	refreshTimeline();
	applyCurrentTimeToRig();
	updateTimeLabel();
}

void AnimationEditorPane::updateTimeLabel()
{
	if (m_timeLabel) {
		auto fmt = [](double s) {
			int total = static_cast<int>(std::round(s * 100.0));
			int mins = total / 6000;
			int secs = (total / 100) % 60;
			int frac = total % 100;
			return QStringLiteral("%1:%2.%3")
				.arg(mins)
				.arg(secs, 2, 10, QLatin1Char('0'))
				.arg(frac, 2, 10, QLatin1Char('0'));
		};
		m_timeLabel->setText(QStringLiteral("%1 / %2").arg(fmt(m_playhead), fmt(m_clip.duration)));
	}
}

void AnimationEditorPane::updateKeyframeControls()
{
	bool hasSel = !m_selectedKeys.empty();
	m_deleteKeyBtn->setEnabled(hasSel);
	m_copyKeyBtn->setEnabled(hasSel);
	m_pasteKeyBtn->setEnabled(!m_copiedKeys.empty());
	if (hasSel) {
		const SelectedKeyRef& first = *m_selectedKeys.begin();
		int idx = m_clip.findKeyframeNear(first.time, 0.005);
		if (idx >= 0) {
			m_interpCombo->blockSignals(true);
			m_interpCombo->setCurrentIndex(m_clip.keyframes[idx].interp == VentusAnim::InterpMode::Constant ? 1 : 0);
			m_interpCombo->blockSignals(false);
		}
	}
}

void AnimationEditorPane::refreshTimeline()
{
	if (m_timeline) {
		QString rigName = QStringLiteral("R6Rig");
		if (auto rig = m_boundRig.lock()) {
			rigName = QString::fromStdString(rig->getName());
		}
		m_timeline->setData(&m_clip, trackJointNames(), m_selectedJoint, &m_selectedKeys, m_playhead, rigName);
	}
}

void AnimationEditorPane::openVanim()
{
	QString path = QFileDialog::getOpenFileName(
		this,
		QStringLiteral("Open Ventus Animation Project"),
		QString(),
		QStringLiteral("Ventus Animation (*.vanim);;JSON (*.json)")
	);
	if (path.isEmpty()) {
		return;
	}
	QString err;
	VentusAnim::AnimationClip loaded;
	if (!VentusAnim::loadVanimFile(path, loaded, &err)) {
		QMessageBox::warning(this, QStringLiteral("Open Failed"), err);
		return;
	}
	stopPlayback();
	m_clip = std::move(loaded);
	m_selectedKeys.clear();
	m_nameEdit->setText(QString::fromStdString(m_clip.name));
	m_durationSpin->setValue(m_clip.duration);
	m_loopBtn->setChecked(m_clip.looped);
	setPlayheadTime(0.0);
	updateKeyframeControls();
}

void AnimationEditorPane::saveVanim()
{
	QString defaultName = QString::fromStdString(sanitizeFilename(m_clip.name)) + ".vanim";
	QString path = QFileDialog::getSaveFileName(
		this, QStringLiteral("Save Ventus Animation Project"), defaultName, QStringLiteral("Ventus Animation (*.vanim)")
	);
	if (path.isEmpty()) {
		return;
	}
	QString err;
	if (!VentusAnim::saveVanimFile(path, m_clip, &err)) {
		QMessageBox::warning(this, QStringLiteral("Save Failed"), err);
		return;
	}
	QMessageBox::information(this, QStringLiteral("Saved"), QStringLiteral("Animation project saved to:\n") + path);
}

void AnimationEditorPane::exportRbxm(bool toContentFolder)
{
	if (m_clip.keyframes.empty()) {
		QMessageBox::warning(this, QStringLiteral("Export"), QStringLiteral("Add at least one keyframe before exporting."));
		return;
	}

	std::string safeName = sanitizeFilename(m_clip.name);
	QString path;
	if (toContentFolder) {
		QString contentRoot = QString::fromStdString(RBX::ContentProvider::singleton().assetFolder());
		if (contentRoot.isEmpty()) {
			contentRoot = QDir::current().filePath(QStringLiteral("content"));
		}
		QDir animDir(QDir(contentRoot).filePath(QStringLiteral("animations")));
		animDir.mkpath(QStringLiteral("."));
		path = animDir.filePath(QString::fromStdString(safeName) + QStringLiteral(".rbxm"));
	}
	else {
		path = QFileDialog::getSaveFileName(
			this,
			QStringLiteral("Export 2007-Compatible .rbxm"),
			QString::fromStdString(safeName) + QStringLiteral(".rbxm"),
			QStringLiteral("Ventus Model (*.rbxm)")
		);
		if (path.isEmpty()) {
			return;
		}
	}

	std::string xml = VentusAnim::compileTo2007Rbxm(m_clip);
	QFile file(path);
	if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
		QMessageBox::warning(this, QStringLiteral("Export Failed"), QStringLiteral("Could not write file:\n") + path);
		return;
	}
	file.write(xml.data(), static_cast<qint64>(xml.size()));
	file.close();

	QString msg = QStringLiteral("Exported 2007-compatible animation model:\n%1").arg(path);
	if (toContentFolder) {
		QString rbxUrl = QStringLiteral("rbxasset://animations/%1.rbxm").arg(QString::fromStdString(safeName));
		msg += QStringLiteral("\n\nUse in any 2007 Lua script:\nlocal anim = game:GetObjects(\"%1\")[1]\nanim.Parent = character")
				   .arg(rbxUrl);
	}
	QMessageBox::information(this, QStringLiteral("Export Complete"), msg);
}

void AnimationEditorPane::publishToPortal()
{
	if (m_clip.keyframes.empty()) {
		QMessageBox::warning(this, QStringLiteral("Publish"), QStringLiteral("Add at least one keyframe before publishing."));
		return;
	}

	QDialog dlg(this);
	dlg.setWindowTitle(QStringLiteral("Publish Animation to Ventus Portal"));
	dlg.setMinimumWidth(420);

	auto* layout = new QVBoxLayout(&dlg);
	auto* form = new QFormLayout();

	QString baseUrl = CRobloxApp::baseUrl();
	if (baseUrl.endsWith('/')) {
		baseUrl.chop(1);
	}

	auto* urlEdit = new QLineEdit(baseUrl, &dlg);
	auto* nameEdit = new QLineEdit(QString::fromStdString(m_clip.name), &dlg);
	auto* descEdit = new QLineEdit(QStringLiteral("Created with Ventus Studio Animation Editor"), &dlg);

	form->addRow(QStringLiteral("Portal URL:"), urlEdit);
	form->addRow(QStringLiteral("Animation Name:"), nameEdit);
	form->addRow(QStringLiteral("Description:"), descEdit);
	auto* authNote = new QLabel(QStringLiteral("Uses your existing Ventus Studio login session (no password required if already signed in)."), &dlg);
	authNote->setStyleSheet(QStringLiteral("color: #5c6370; font-size: 10px;"));
	authNote->setWordWrap(true);
	layout->addLayout(form);
	layout->addWidget(authNote);

	auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
	buttons->button(QDialogButtonBox::Ok)->setText(QStringLiteral("Publish"));
	QObject::connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
	QObject::connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
	layout->addWidget(buttons);

	if (dlg.exec() != QDialog::Accepted) {
		return;
	}

	m_clip.name = nameEdit->text().trimmed().toStdString();
	m_nameEdit->setText(QString::fromStdString(m_clip.name));

	std::string rbxmXml = VentusAnim::compileTo2007Rbxm(m_clip);

	QJsonObject payload;
	payload["name"] = QString::fromStdString(m_clip.name);
	payload["description"] = descEdit->text().trimmed();
	payload["category"] = QStringLiteral("Animations");
	payload["rbxm"] = QString::fromUtf8(rbxmXml.data(), static_cast<int>(rbxmXml.size()));

	const QString payloadJson = QString::fromUtf8(QJsonDocument(payload).toJson(QJsonDocument::Compact));

	QString targetBase = urlEdit->text().trimmed();
	if (targetBase.endsWith('/')) {
		targetBase.chop(1);
	}
	const QString authCheckUrl = targetBase + QStringLiteral("/Studio/SaveModel.aspx");

	// Use Studio's existing WebView2 session cookie to upload without asking for ID/PW.
	// If not signed in yet, the dialog displays the Portal login form once and auto-uploads after sign-in.
	std::string response;
	bool gotResponse = false;
	{
		class PublishBrowserView : public CHtmlView
		{
		public:
			PublishBrowserView(QDialog* owner, const QString& payloadJson, std::string* outResp, bool* outGot)
				: CHtmlView(owner), m_owner(owner), m_payloadJson(payloadJson), m_outResp(outResp), m_outGot(outGot)
			{
			}

		protected:
			void OnDocumentComplete(const std::string& url) override
			{
				if (url.find("/Studio/SaveModel") == std::string::npos) {
					return;
				}
				const QString js = QStringLiteral(
					"(function(){"
					"if(document.querySelector('input[type=\"password\"]')){return;}"
					"if(window.__ventusAnimUploading){return;}"
					"window.__ventusAnimUploading=true;"
					"var status=document.getElementById('UploadStatus');"
					"if(status){status.style.display='block';status.innerHTML='Publishing animation...';}"
					"fetch('/api/assets/upload',{"
					"method:'POST',"
					"credentials:'same-origin',"
					"headers:{'Content-Type':'application/json'},"
					"body:%1"
					"}).then(function(r){return r.text();})"
					".then(function(txt){document.title='VENTUS_ANIM_RESULT:'+txt;})"
					".catch(function(e){document.title='VENTUS_ANIM_RESULT:'+JSON.stringify({ok:false,error:String(e)});});"
					"})();"
				).arg(CHtmlView::quoteScriptString(m_payloadJson));
				ExecuteScript(js);
			}

			void OnTitleChange(const std::string& text) override
			{
				CHtmlView::OnTitleChange(text);
				static const std::string kPrefix = "VENTUS_ANIM_RESULT:";
				if (text.rfind(kPrefix, 0) == 0) {
					*m_outResp = text.substr(kPrefix.size());
					*m_outGot = true;
					m_owner->accept();
				}
			}

		private:
			QDialog* m_owner;
			QString m_payloadJson;
			std::string* m_outResp;
			bool* m_outGot;
		};

		QDialog authDlg(this);
		authDlg.setWindowTitle(QStringLiteral("Publishing Animation..."));
		authDlg.resize(480, 380);
		auto* authLayout = new QVBoxLayout(&authDlg);
		authLayout->setContentsMargins(0, 0, 0, 0);
		auto* browser = new PublishBrowserView(&authDlg, payloadJson, &response, &gotResponse);
		authLayout->addWidget(browser);
		if (!browser->create()) {
			QMessageBox::warning(this, QStringLiteral("Publish Failed"), QStringLiteral("Could not initialize Studio WebView."));
			return;
		}
		browser->Navigate(authCheckUrl);
		if (authDlg.exec() != QDialog::Accepted || !gotResponse) {
			return;
		}
	}

	QJsonDocument respDoc = QJsonDocument::fromJson(QByteArray::fromStdString(response));
	QJsonObject obj = respDoc.object();
	if (!obj.value("ok").toBool(false)) {
		QString err = obj.value("error").toString(QString::fromStdString(response));
		QMessageBox::warning(this, QStringLiteral("Publish Failed"), err);
		return;
	}

	const qint64 assetId = obj.value("asset_id").toInteger();
	const QString venUri = obj.value("venasset_uri").toString(QStringLiteral("venassetid://%1").arg(assetId));
	const QString luaSnippet = obj.value("lua_snippet").toString();

	QDialog resDlg(this);
	resDlg.setWindowTitle(QStringLiteral("Animation Published!"));
	resDlg.setMinimumWidth(480);
	auto* resLayout = new QVBoxLayout(&resDlg);

	resLayout->addWidget(new QLabel(QStringLiteral("<b>Published successfully!</b>")));
	resLayout->addWidget(new QLabel(QStringLiteral("Asset ID: <b>%1</b>").arg(assetId)));
	resLayout->addWidget(new QLabel(QStringLiteral("Ventus URI: <code>%1</code>").arg(venUri)));
	resLayout->addWidget(new QLabel(QStringLiteral("2007 Lua Usage (paste into any Place script):")));

	auto* snippetBox = new QTextEdit(&resDlg);
	snippetBox->setReadOnly(true);
	snippetBox->setMaximumHeight(85);
	snippetBox->setPlainText(luaSnippet);
	resLayout->addWidget(snippetBox);

	auto* copyRow = new QHBoxLayout();
	auto* copyIdBtn = new QPushButton(QStringLiteral("Copy Asset ID"), &resDlg);
	QObject::connect(copyIdBtn, &QPushButton::clicked, &resDlg, [assetId]() {
		QApplication::clipboard()->setText(QString::number(assetId));
	});
	copyRow->addWidget(copyIdBtn);

	auto* copyLuaBtn = new QPushButton(QStringLiteral("Copy Lua Snippet"), &resDlg);
	QObject::connect(copyLuaBtn, &QPushButton::clicked, &resDlg, [luaSnippet]() {
		QApplication::clipboard()->setText(luaSnippet);
	});
	copyRow->addWidget(copyLuaBtn);
	copyRow->addStretch();

	auto* closeBtn = new QPushButton(QStringLiteral("Close"), &resDlg);
	QObject::connect(closeBtn, &QPushButton::clicked, &resDlg, &QDialog::accept);
	copyRow->addWidget(closeBtn);

	resLayout->addLayout(copyRow);
	resDlg.exec();
}
