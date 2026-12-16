#include "AnimationEditorPane.h"

#include "DocView.h"
#include "MainFrm.h"
#include "Roblox.h"
#include "RobloxDoc.h"
#include "humanoid/Humanoid.h"
#include "util/ContentProvider.h"
#include "util/Http.h"
#include "util/NormalId.h"
#include "util/SurfaceType.h"
#include "v8datamodel/BrickColor.h"
#include "v8datamodel/DataModel.h"
#include "v8datamodel/JointInstance.h"
#include "v8datamodel/ModelInstance.h"
#include "v8datamodel/PartInstance.h"
#include "v8datamodel/Selection.h"
#include "v8datamodel/Workspace.h"

#include <G3D/Matrix3.h>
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
#include <QSlider>
#include <QSplitter>
#include <QTextEdit>
#include <QTimer>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>
#include <sstream>

namespace {

constexpr double kDegToRad = 3.14159265358979323846 / 180.0;
constexpr int kHeaderWidth = 128;
constexpr int kRulerHeight = 24;
constexpr int kRowHeight = 24;
constexpr int kRightPad = 14;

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

} // namespace

// ============================================================================
// Multi-Track Per-Joint Dope Sheet Timeline Widget
// ============================================================================

class TimelineWidget : public QWidget
{
public:
	explicit TimelineWidget(QWidget* parent = nullptr) : QWidget(parent)
	{
		setMinimumHeight(kRulerHeight + 5 * kRowHeight + 8);
		setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
		setMouseTracking(true);
		setFocusPolicy(Qt::ClickFocus);
	}

	void setData(
		const VentusAnim::AnimationClip* clip,
		const std::vector<std::string>& tracks,
		const std::string& activeJoint,
		const std::set<SelectedKeyRef>* selectedKeys,
		double playhead
	)
	{
		m_clip = clip;
		m_tracks = tracks;
		m_activeJoint = activeJoint;
		m_selectedKeys = selectedKeys;
		m_playhead = playhead;
		setMinimumHeight(kRulerHeight + std::max(5, static_cast<int>(m_tracks.size())) * kRowHeight + 6);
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

		auto timeToX = [&](double t) -> double {
			return kHeaderWidth + std::clamp(t / dur, 0.0, 1.0) * trackW;
		};

		// Background
		p.fillRect(rect(), QColor(30, 34, 42));
		// Header background
		p.fillRect(0, 0, kHeaderWidth, h, QColor(38, 43, 53));
		// Ruler background
		p.fillRect(0, 0, w, kRulerHeight, QColor(46, 52, 64));

		QFont smallFont = font();
		smallFont.setPointSize(8);
		p.setFont(smallFont);

		p.setPen(QColor(180, 190, 208));
		p.drawText(6, 0, kHeaderWidth - 10, kRulerHeight, Qt::AlignVCenter | Qt::AlignLeft, QStringLiteral("Joint Tracks"));

		// Ruler ticks & vertical grid lines
		double step = 0.25;
		if (dur > 10.0) {
			step = 1.0;
		}
		else if (dur > 4.0) {
			step = 0.5;
		}
		for (double t = 0.0; t <= dur + 1e-4; t += step) {
			int x = static_cast<int>(std::round(timeToX(t)));
			p.setPen(QColor(110, 120, 138));
			p.drawLine(x, 16, x, kRulerHeight);
			p.setPen(QColor(46, 52, 64));
			p.drawLine(x, kRulerHeight, x, h - 1);
			p.setPen(QColor(210, 218, 232));
			p.drawText(x - 16, 2, 36, 14, Qt::AlignCenter, QString::number(t, 'f', step < 1.0 ? 2 : 0) + "s");
		}

		// Per-joint rows
		for (int row = 0; row < static_cast<int>(m_tracks.size()); ++row) {
			const int y0 = kRulerHeight + row * kRowHeight;
			const int cy = y0 + kRowHeight / 2;
			const bool isActive = (m_tracks[row] == m_activeJoint);

			if (isActive) {
				p.fillRect(0, y0, kHeaderWidth, kRowHeight, QColor(58, 92, 138));
				p.fillRect(kHeaderWidth, y0, w - kHeaderWidth, kRowHeight, QColor(42, 50, 64));
			}
			else if (row % 2 == 1) {
				p.fillRect(kHeaderWidth, y0, w - kHeaderWidth, kRowHeight, QColor(34, 38, 48));
			}

			// Row divider
			p.setPen(QColor(50, 56, 68));
			p.drawLine(0, y0 + kRowHeight - 1, w, y0 + kRowHeight - 1);

			// Joint name label
			p.setPen(isActive ? Qt::white : QColor(200, 208, 222));
			p.drawText(8, y0, kHeaderWidth - 12, kRowHeight, Qt::AlignVCenter | Qt::AlignLeft, QString::fromStdString(m_tracks[row]));

			// Keyframes on this joint's track
			if (m_clip) {
				for (const auto& kf : m_clip->keyframes) {
					if (kf.poses.find(m_tracks[row]) == kf.poses.end()) {
						continue;
					}
					double kx = timeToX(kf.time);
					SelectedKeyRef ref{m_tracks[row], kf.time};
					bool sel = (m_selectedKeys && m_selectedKeys->find(ref) != m_selectedKeys->end());

					QColor fill = (kf.interp == VentusAnim::InterpMode::Constant)
									  ? QColor(245, 166, 35)
									  : QColor(72, 196, 255);
					if (sel) {
						fill = QColor(255, 232, 66);
					}
					p.setBrush(fill);
					p.setPen(QPen(sel ? Qt::white : QColor(18, 22, 28), sel ? 1.8 : 1.1));

					if (kf.interp == VentusAnim::InterpMode::Constant) {
						p.drawRect(QRectF(kx - 5.0, cy - 5.0, 10.0, 10.0));
					}
					else {
						QPolygonF poly;
						poly << QPointF(kx, cy - 6.0)
							 << QPointF(kx + 6.0, cy)
							 << QPointF(kx, cy + 6.0)
							 << QPointF(kx - 6.0, cy);
						p.drawPolygon(poly);
					}
				}
			}
		}

		// Vertical separator between header and track area
		p.setBrush(Qt::NoBrush);
		p.setPen(QColor(72, 80, 96));
		p.drawLine(kHeaderWidth, 0, kHeaderWidth, h);
		p.drawLine(0, kRulerHeight, w, kRulerHeight);
		p.drawRect(0, 0, w - 1, h - 1);

		// Playhead
		double px = timeToX(m_playhead);
		p.setPen(QPen(QColor(235, 72, 72), 2.0));
		p.drawLine(QPointF(px, 0), QPointF(px, h));
		QPolygonF head;
		head << QPointF(px - 6.0, 0) << QPointF(px + 6.0, 0) << QPointF(px, 10.0);
		p.setBrush(QColor(235, 72, 72));
		p.setPen(Qt::NoPen);
		p.drawPolygon(head);

		// Marquee box selection overlay
		if (m_boxSelecting) {
			QRectF box = QRectF(m_boxStart, m_boxEnd).normalized();
			p.fillRect(box, QColor(80, 160, 255, 55));
			p.setPen(QPen(QColor(110, 190, 255), 1.2, Qt::DashLine));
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

		// 1. Clicked on left header column -> select joint track
		if (pos.x() < kHeaderWidth) {
			int row = yToRow(pos.y());
			if (row >= 0 && row < static_cast<int>(m_tracks.size()) && onSelectTrack) {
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

		// 3. Check if clicked directly on a keyframe diamond
		int row = yToRow(pos.y());
		if (row >= 0 && row < static_cast<int>(m_tracks.size())) {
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
				for (int row = 0; row < static_cast<int>(m_tracks.size()); ++row) {
					double cy = kRulerHeight + row * kRowHeight + kRowHeight * 0.5;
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
		if (y < kRulerHeight) {
			return -1;
		}
		return static_cast<int>((y - kRulerHeight) / kRowHeight);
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
	m_selectedJoint = "Right Shoulder";

	m_playTimer = new QTimer(this);
	m_playTimer->setInterval(33);
	QObject::connect(m_playTimer, &QTimer::timeout, this, [this]() { onPlaybackTick(); });

	m_selSyncTimer = new QTimer(this);
	m_selSyncTimer->setInterval(150);
	QObject::connect(m_selSyncTimer, &QTimer::timeout, this, [this]() { pollViewportSelection(); });
	m_selSyncTimer->start();

	buildUi();
	refreshTimeline();
	updateTimeLabel();
	updateKeyframeControls();
}

AnimationEditorPane::~AnimationEditorPane()
{
	if (m_selSyncTimer) {
		m_selSyncTimer->stop();
	}
	stopPlayback();
	restoreRigPose();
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
		names = {"Neck", "Right Shoulder", "Left Shoulder", "Right Hip", "Left Hip"};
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
	auto* root = new QVBoxLayout(this);
	root->setContentsMargins(6, 6, 6, 6);
	root->setSpacing(6);

	// --- Top Bar: Rig, Transport, File/Export ---
	auto* topRow = new QHBoxLayout();
	topRow->setSpacing(6);

	auto* selectRigBtn = new QPushButton(QStringLiteral("Select Rig"), this);
	selectRigBtn->setToolTip(QStringLiteral("Bind to the currently selected R6 character model"));
	QObject::connect(selectRigBtn, &QPushButton::clicked, this, [this]() { bindSelectedRig(); });
	topRow->addWidget(selectRigBtn);

	auto* insertRigBtn = new QPushButton(QStringLiteral("Insert R6 Rig"), this);
	insertRigBtn->setToolTip(QStringLiteral("Spawn a ready-to-animate 2007 R6 Dummy in Workspace"));
	QObject::connect(insertRigBtn, &QPushButton::clicked, this, [this]() { insertDummyR6Rig(); });
	topRow->addWidget(insertRigBtn);

	m_rigLabel = new QLabel(QStringLiteral("Rig: (None)"), this);
	m_rigLabel->setStyleSheet(QStringLiteral("font-weight: bold; color: #2b547e;"));
	topRow->addWidget(m_rigLabel);

	topRow->addSpacing(6);
	topRow->addWidget(new QLabel(QStringLiteral("Name:"), this));
	m_nameEdit = new QLineEdit(QString::fromStdString(m_clip.name), this);
	m_nameEdit->setMaximumWidth(130);
	QObject::connect(m_nameEdit, &QLineEdit::textChanged, this, [this](const QString& text) {
		m_clip.name = text.trimmed().toStdString();
	});
	topRow->addWidget(m_nameEdit);

	topRow->addSpacing(6);
	m_playBtn = new QPushButton(QStringLiteral("Play"), this);
	m_playBtn->setMinimumWidth(60);
	m_playBtn->setToolTip(QStringLiteral("Play / Pause (Space)"));
	QObject::connect(m_playBtn, &QPushButton::clicked, this, [this]() { togglePlayPause(); });
	topRow->addWidget(m_playBtn);

	auto* stopBtn = new QPushButton(QStringLiteral("Stop"), this);
	QObject::connect(stopBtn, &QPushButton::clicked, this, [this]() { stopPlayback(); });
	topRow->addWidget(stopBtn);

	m_loopCheck = new QCheckBox(QStringLiteral("Loop"), this);
	m_loopCheck->setChecked(m_clip.looped);
	QObject::connect(m_loopCheck, &QCheckBox::toggled, this, [this](bool checked) { m_clip.looped = checked; });
	topRow->addWidget(m_loopCheck);

	m_autoKeyCheck = new QCheckBox(QStringLiteral("Auto-Key"), this);
	m_autoKeyCheck->setChecked(m_autoKey);
	m_autoKeyCheck->setToolTip(QStringLiteral("Automatically create/update a keyframe when moving a joint slider"));
	QObject::connect(m_autoKeyCheck, &QCheckBox::toggled, this, [this](bool checked) { m_autoKey = checked; });
	topRow->addWidget(m_autoKeyCheck);

	topRow->addWidget(new QLabel(QStringLiteral("Len:"), this));
	m_durationSpin = new QDoubleSpinBox(this);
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

	m_timeLabel = new QLabel(this);
	m_timeLabel->setMinimumWidth(86);
	topRow->addWidget(m_timeLabel);

	topRow->addStretch();

	auto* openBtn = new QPushButton(QStringLiteral("Open .vanim"), this);
	QObject::connect(openBtn, &QPushButton::clicked, this, [this]() { openVanim(); });
	topRow->addWidget(openBtn);

	auto* saveBtn = new QPushButton(QStringLiteral("Save .vanim"), this);
	QObject::connect(saveBtn, &QPushButton::clicked, this, [this]() { saveVanim(); });
	topRow->addWidget(saveBtn);

	auto* exportBtn = new QPushButton(QStringLiteral("Export .rbxm"), this);
	QObject::connect(exportBtn, &QPushButton::clicked, this, [this]() { exportRbxm(false); });
	topRow->addWidget(exportBtn);

	auto* saveLocalBtn = new QPushButton(QStringLiteral("Save content/"), this);
	QObject::connect(saveLocalBtn, &QPushButton::clicked, this, [this]() { exportRbxm(true); });
	topRow->addWidget(saveLocalBtn);

	auto* publishBtn = new QPushButton(QStringLiteral("Publish (Asset ID)"), this);
	publishBtn->setStyleSheet(QStringLiteral("font-weight: bold;"));
	QObject::connect(publishBtn, &QPushButton::clicked, this, [this]() { publishToPortal(); });
	topRow->addWidget(publishBtn);

	root->addLayout(topRow);

	// --- Main Splitter: Left Pose Sliders | Right Per-Joint Dope Sheet ---
	auto* splitter = new QSplitter(Qt::Horizontal, this);

	// Left panel: Pose sliders for the active joint
	auto* poseBox = new QWidget(splitter);
	auto* poseLayout = new QVBoxLayout(poseBox);
	poseLayout->setContentsMargins(2, 0, 4, 0);
	poseLayout->setSpacing(4);

	m_jointLabel = new QLabel(QStringLiteral("Joint: Right Shoulder"), poseBox);
	m_jointLabel->setStyleSheet(QStringLiteral("font-weight: bold;"));
	poseLayout->addWidget(m_jointLabel);

	auto* poseGrid = new QGridLayout();
	poseGrid->setSpacing(4);

	const char* rotLabels[3] = {"Rot X", "Rot Y", "Rot Z"};
	const char* posLabels[3] = {"Pos X", "Pos Y", "Pos Z"};

	for (int i = 0; i < 3; ++i) {
		poseGrid->addWidget(new QLabel(QString::fromLatin1(rotLabels[i]), poseBox), i, 0);
		m_rotSliders[i] = new QSlider(Qt::Horizontal, poseBox);
		m_rotSliders[i]->setRange(-1800, 1800);
		m_rotSliders[i]->setValue(0);
		poseGrid->addWidget(m_rotSliders[i], i, 1);

		m_rotSpins[i] = new QDoubleSpinBox(poseBox);
		m_rotSpins[i]->setRange(-180.0, 180.0);
		m_rotSpins[i]->setDecimals(1);
		m_rotSpins[i]->setSingleStep(5.0);
		m_rotSpins[i]->setSuffix(QStringLiteral("°"));
		poseGrid->addWidget(m_rotSpins[i], i, 2);

		QObject::connect(m_rotSliders[i], &QSlider::valueChanged, this, [this, i](int v) {
			if (m_updatingSliders) {
				return;
			}
			m_updatingSliders = true;
			m_rotSpins[i]->setValue(v / 10.0);
			m_updatingSliders = false;
			onPoseSliderEdited();
		});
		QObject::connect(m_rotSpins[i], qOverload<double>(&QDoubleSpinBox::valueChanged), this, [this, i](double v) {
			if (m_updatingSliders) {
				return;
			}
			m_updatingSliders = true;
			m_rotSliders[i]->setValue(static_cast<int>(std::round(v * 10.0)));
			m_updatingSliders = false;
			onPoseSliderEdited();
		});

		poseGrid->addWidget(new QLabel(QString::fromLatin1(posLabels[i]), poseBox), i, 3);
		m_posSliders[i] = new QSlider(Qt::Horizontal, poseBox);
		m_posSliders[i]->setRange(-500, 500);
		m_posSliders[i]->setValue(0);
		poseGrid->addWidget(m_posSliders[i], i, 4);

		m_posSpins[i] = new QDoubleSpinBox(poseBox);
		m_posSpins[i]->setRange(-5.0, 5.0);
		m_posSpins[i]->setDecimals(2);
		m_posSpins[i]->setSingleStep(0.1);
		poseGrid->addWidget(m_posSpins[i], i, 5);

		QObject::connect(m_posSliders[i], &QSlider::valueChanged, this, [this, i](int v) {
			if (m_updatingSliders) {
				return;
			}
			m_updatingSliders = true;
			m_posSpins[i]->setValue(v / 100.0);
			m_updatingSliders = false;
			onPoseSliderEdited();
		});
		QObject::connect(m_posSpins[i], qOverload<double>(&QDoubleSpinBox::valueChanged), this, [this, i](double v) {
			if (m_updatingSliders) {
				return;
			}
			m_updatingSliders = true;
			m_posSliders[i]->setValue(static_cast<int>(std::round(v * 100.0)));
			m_updatingSliders = false;
			onPoseSliderEdited();
		});
	}
	poseLayout->addLayout(poseGrid);

	auto* resetRow = new QHBoxLayout();
	auto* resetJointBtn = new QPushButton(QStringLiteral("Reset Joint (R)"), poseBox);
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
	resetRow->addWidget(resetJointBtn);

	auto* resetAllBtn = new QPushButton(QStringLiteral("Reset All"), poseBox);
	QObject::connect(resetAllBtn, &QPushButton::clicked, this, [this]() {
		m_currentPose.clear();
		syncSlidersFromCurrentPose();
		applyPoseMapToRig(m_currentPose);
	});
	resetRow->addWidget(resetAllBtn);
	resetRow->addStretch();
	poseLayout->addLayout(resetRow);

	auto* hintLabel = new QLabel(
		QStringLiteral("Shortcuts: Space=Play | ←/→=Frame | Shift+←/→=Key | K=Key | Drag=Box-Select | Ctrl+C/V | Del | R=Reset"),
		poseBox
	);
	hintLabel->setStyleSheet(QStringLiteral("color: #666666; font-size: 10px;"));
	hintLabel->setWordWrap(true);
	poseLayout->addWidget(hintLabel);

	splitter->addWidget(poseBox);

	// Right panel: Keyframe action bar + Per-joint Dope Sheet Timeline
	auto* timeBox = new QWidget(splitter);
	auto* timeLayout = new QVBoxLayout(timeBox);
	timeLayout->setContentsMargins(0, 0, 0, 0);
	timeLayout->setSpacing(4);

	auto* kfBar = new QHBoxLayout();
	kfBar->setSpacing(4);
	auto* addKeyBtn = new QPushButton(QStringLiteral("+ Key Joint (K)"), timeBox);
	QObject::connect(addKeyBtn, &QPushButton::clicked, this, [this]() { addKeyAtPlayheadForSelectedJoint(); });
	kfBar->addWidget(addKeyBtn);

	auto* addAllKeyBtn = new QPushButton(QStringLiteral("+ Key All"), timeBox);
	QObject::connect(addAllKeyBtn, &QPushButton::clicked, this, [this]() { addKeyAtPlayheadForAllJoints(); });
	kfBar->addWidget(addAllKeyBtn);

	m_deleteKeyBtn = new QPushButton(QStringLiteral("Delete"), timeBox);
	QObject::connect(m_deleteKeyBtn, &QPushButton::clicked, this, [this]() { deleteSelectedKeys(); });
	kfBar->addWidget(m_deleteKeyBtn);

	m_copyKeyBtn = new QPushButton(QStringLiteral("Copy"), timeBox);
	QObject::connect(m_copyKeyBtn, &QPushButton::clicked, this, [this]() { copySelectedKeys(); });
	kfBar->addWidget(m_copyKeyBtn);

	m_pasteKeyBtn = new QPushButton(QStringLiteral("Paste"), timeBox);
	QObject::connect(m_pasteKeyBtn, &QPushButton::clicked, this, [this]() { pasteCopiedKeysAtPlayhead(); });
	kfBar->addWidget(m_pasteKeyBtn);

	kfBar->addWidget(new QLabel(QStringLiteral("Interp:"), timeBox));
	m_interpCombo = new QComboBox(timeBox);
	m_interpCombo->addItem(QStringLiteral("Linear"));
	m_interpCombo->addItem(QStringLiteral("Constant (Snap)"));
	QObject::connect(m_interpCombo, qOverload<int>(&QComboBox::currentIndexChanged), this, [this](int idx) {
		onInterpChanged(idx);
	});
	kfBar->addWidget(m_interpCombo);
	kfBar->addStretch();
	timeLayout->addLayout(kfBar);

	m_timeline = new TimelineWidget(timeBox);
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
				m_jointLabel->setText(QStringLiteral("Joint: %1").arg(QString::fromStdString(m_selectedJoint)));
			}
			m_playhead = k.time;
			applyCurrentTimeToRig();
			updateTimeLabel();
		}
		refreshTimeline();
		updateKeyframeControls();
	};
	m_timeline->onDragSelectedKeys = [this](double delta) { moveSelectedKeysByDelta(delta); };
	timeLayout->addWidget(m_timeline);

	splitter->addWidget(timeBox);
	splitter->setStretchFactor(0, 2);
	splitter->setStretchFactor(1, 3);

	root->addWidget(splitter, 1);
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
		m_jointLabel->setText(QStringLiteral("Joint: %1").arg(QString::fromStdString(m_selectedJoint)));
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
	{
		RBX::DataModel::Lock lock(dm);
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
		makePart("Head", G3D::Vector3(2.0f, 1.0f, 1.0f), G3D::Vector3(0.0f, 6.5f, 0.0f), RBX::BrickColor(24), false);
		makePart("Torso", G3D::Vector3(2.0f, 2.0f, 1.0f), G3D::Vector3(0.0f, 5.0f, 0.0f), RBX::BrickColor(23), true);
		makePart("Left Arm", G3D::Vector3(1.0f, 2.0f, 1.0f), G3D::Vector3(-1.5f, 5.0f, 0.0f), RBX::BrickColor(24), false);
		makePart("Right Arm", G3D::Vector3(1.0f, 2.0f, 1.0f), G3D::Vector3(1.5f, 5.0f, 0.0f), RBX::BrickColor(24), false);
		makePart("Left Leg", G3D::Vector3(1.0f, 2.0f, 1.0f), G3D::Vector3(-0.5f, 3.0f, 0.0f), RBX::BrickColor(119), false);
		makePart("Right Leg", G3D::Vector3(1.0f, 2.0f, 1.0f), G3D::Vector3(0.5f, 3.0f, 0.0f), RBX::BrickColor(119), false);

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
			if (auto* torso = dynamic_cast<RBX::PartInstance*>(model->findFirstChildByName("Torso"))) {
				if (!torso->findFirstChildByName("Right Shoulder")) {
					hum->buildJoints();
				}
			}
		}

		std::vector<std::shared_ptr<RBX::AutoJoint>> found;
		model->visitDescendents([&found](const std::shared_ptr<RBX::Instance>& inst) {
			if (auto joint = std::dynamic_pointer_cast<RBX::AutoJoint>(inst)) {
				found.push_back(joint);
			}
		});

		// Sort standard R6 joints in a clean top-to-bottom order
		auto rank = [](const std::string& n) -> int {
			if (n == "Neck") return 0;
			if (n == "Right Shoulder") return 1;
			if (n == "Left Shoulder") return 2;
			if (n == "Right Hip") return 3;
			if (n == "Left Hip") return 4;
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
			m_jointLabel->setText(QStringLiteral("Joint: %1").arg(QString::fromStdString(m_selectedJoint)));
		}
	}
	refreshTimeline();
	applyCurrentTimeToRig();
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
			RBX::PartInstance* p0 = j->getPart0();
			RBX::PartInstance* p1 = j->getPart1();
			if (p0 && p1) {
				p1->setCoordinateFrame(p0->getCoordinateFrame() * bj.baseC0 * j->getC1().inverse());
			}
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

		// Directly update Part1's CFrame in Studio edit mode so Hip/Neck/Shoulder all update immediately
		// even when physics is paused or legs were touching another part.
		RBX::PartInstance* p0 = j->getPart0();
		RBX::PartInstance* p1 = j->getPart1();
		if (p0 && p1) {
			p1->setCoordinateFrame(p0->getCoordinateFrame() * newC0 * j->getC1().inverse());
		}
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
	VentusAnim::JointPose p;
	auto it = m_currentPose.find(m_selectedJoint);
	if (it != m_currentPose.end()) {
		p = it->second;
	}

	m_updatingSliders = true;
	double rot[3] = {p.rx, p.ry, p.rz};
	double pos[3] = {p.px, p.py, p.pz};
	for (int i = 0; i < 3; ++i) {
		m_rotSpins[i]->setValue(rot[i]);
		m_rotSliders[i]->setValue(static_cast<int>(std::round(rot[i] * 10.0)));
		m_posSpins[i]->setValue(pos[i]);
		m_posSliders[i]->setValue(static_cast<int>(std::round(pos[i] * 100.0)));
	}
	m_updatingSliders = false;
}

void AnimationEditorPane::onPoseSliderEdited()
{
	if (m_selectedJoint.empty()) {
		return;
	}
	VentusAnim::JointPose p;
	p.rx = m_rotSpins[0]->value();
	p.ry = m_rotSpins[1]->value();
	p.rz = m_rotSpins[2]->value();
	p.px = m_posSpins[0]->value();
	p.py = m_posSpins[1]->value();
	p.pz = m_posSpins[2]->value();
	m_currentPose[m_selectedJoint] = p;
	applyPoseMapToRig(m_currentPose);

	if (m_autoKey) {
		VentusAnim::InterpMode mode =
			(m_interpCombo && m_interpCombo->currentIndex() == 1)
				? VentusAnim::InterpMode::Constant
				: VentusAnim::InterpMode::Linear;
		m_clip.setJointKey(m_playhead, m_selectedJoint, p, mode);
		m_selectedKeys.clear();
		int idx = m_clip.findKeyframeNear(m_playhead, 0.015);
		if (idx >= 0) {
			m_selectedKeys.insert(SelectedKeyRef{m_selectedJoint, m_clip.keyframes[idx].time});
		}
		refreshTimeline();
		updateKeyframeControls();
	}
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
		int idx = m_clip.findKeyframeNear(ref.time, 0.005);
		if (idx >= 0) {
			m_clip.keyframes[idx].poses.erase(ref.joint);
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
		m_playBtn->setText(QStringLiteral("Play"));
		return;
	}
	if (m_playhead >= m_clip.duration) {
		m_playhead = 0.0;
	}
	m_playing = true;
	m_elapsed.start();
	m_playTimer->start();
	m_playBtn->setText(QStringLiteral("Pause"));
}

void AnimationEditorPane::stopPlayback()
{
	m_playing = false;
	if (m_playTimer) {
		m_playTimer->stop();
	}
	if (m_playBtn) {
		m_playBtn->setText(QStringLiteral("Play"));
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
		m_timeLabel->setText(
			QStringLiteral("%1s / %2s").arg(m_playhead, 0, 'f', 2).arg(m_clip.duration, 0, 'f', 2)
		);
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
		m_timeline->setData(&m_clip, trackJointNames(), m_selectedJoint, &m_selectedKeys, m_playhead);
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
	m_loopCheck->setChecked(m_clip.looped);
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
	static QString s_lastUser;
	auto* userEdit = new QLineEdit(s_lastUser, &dlg);
	auto* passEdit = new QLineEdit(&dlg);
	passEdit->setEchoMode(QLineEdit::Password);

	form->addRow(QStringLiteral("Portal URL:"), urlEdit);
	form->addRow(QStringLiteral("Animation Name:"), nameEdit);
	form->addRow(QStringLiteral("Description:"), descEdit);
	form->addRow(QStringLiteral("Ventus Username:"), userEdit);
	form->addRow(QStringLiteral("Ventus Password:"), passEdit);
	layout->addLayout(form);

	auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
	buttons->button(QDialogButtonBox::Ok)->setText(QStringLiteral("Publish"));
	QObject::connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
	QObject::connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
	layout->addWidget(buttons);

	if (dlg.exec() != QDialog::Accepted) {
		return;
	}

	s_lastUser = userEdit->text().trimmed();
	m_clip.name = nameEdit->text().trimmed().toStdString();
	m_nameEdit->setText(QString::fromStdString(m_clip.name));

	std::string rbxmXml = VentusAnim::compileTo2007Rbxm(m_clip);

	QJsonObject payload;
	payload["name"] = QString::fromStdString(m_clip.name);
	payload["description"] = descEdit->text().trimmed();
	payload["category"] = QStringLiteral("Animations");
	payload["username"] = userEdit->text().trimmed();
	payload["password"] = passEdit->text();
	payload["rbxm"] = QString::fromUtf8(rbxmXml.data(), static_cast<int>(rbxmXml.size()));

	QByteArray jsonBytes = QJsonDocument(payload).toJson(QJsonDocument::Compact);
	std::istringstream reqStream(std::string(jsonBytes.constData(), static_cast<size_t>(jsonBytes.size())));

	QString targetUrl = urlEdit->text().trimmed();
	if (targetUrl.endsWith('/')) {
		targetUrl.chop(1);
	}
	targetUrl += QStringLiteral("/api/assets/upload");

	std::string response;
	try {
		RBX::Http http(targetUrl.toStdString());
		http.additionalHeaders = "Content-Type: application/json\r\n";
		http.post(reqStream, false, response);
	}
	catch (const std::exception& ex) {
		QMessageBox::warning(
			this,
			QStringLiteral("Publish Failed"),
			QStringLiteral("HTTP error: %1").arg(QString::fromLocal8Bit(ex.what()))
		);
		return;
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
