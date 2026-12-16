#include "AnimationEditorPane.h"

#include "DocView.h"
#include "MainFrm.h"
#include "Roblox.h"
#include "RobloxDoc.h"
#include "humanoid/Humanoid.h"
#include "util/ContentProvider.h"
#include "util/Http.h"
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
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPolygonF>
#include <QPushButton>
#include <QSlider>
#include <QSplitter>
#include <QTextEdit>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>
#include <sstream>

namespace {

constexpr double kDegToRad = 3.14159265358979323846 / 180.0;
constexpr int kTimelineLeftPad = 14;
constexpr int kTimelineRightPad = 14;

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

} // namespace

// ============================================================================
// Interactive Timeline Widget
// ============================================================================

class TimelineWidget : public QWidget
{
public:
	explicit TimelineWidget(QWidget* parent = nullptr) : QWidget(parent)
	{
		setMinimumHeight(88);
		setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
		setMouseTracking(true);
	}

	void setClip(const VentusAnim::AnimationClip* clip)
	{
		m_clip = clip;
		update();
	}

	void setPlayhead(double t)
	{
		m_playhead = t;
		update();
	}

	void setSelectedKeyframe(int idx)
	{
		m_selectedKeyframe = idx;
		update();
	}

	std::function<void(double)> onScrub;
	std::function<void(int)> onSelectKeyframe;
	std::function<void(int, double)> onMoveKeyframe;

protected:
	void paintEvent(QPaintEvent*) override
	{
		QPainter p(this);
		p.setRenderHint(QPainter::Antialiasing, true);

		const int w = width();
		const int h = height();
		const double dur = (m_clip && m_clip->duration > 0.05) ? m_clip->duration : 2.0;

		// Background
		p.fillRect(rect(), QColor(34, 38, 46));
		p.fillRect(0, 0, w, 24, QColor(46, 52, 64));
		p.setPen(QColor(72, 80, 96));
		p.drawLine(0, 24, w, 24);
		p.drawRect(0, 0, w - 1, h - 1);

		const int trackW = std::max(1, w - kTimelineLeftPad - kTimelineRightPad);
		auto timeToX = [&](double t) -> double {
			return kTimelineLeftPad + std::clamp(t / dur, 0.0, 1.0) * trackW;
		};

		// Ruler ticks
		double step = 0.25;
		if (dur > 10.0) {
			step = 1.0;
		}
		else if (dur > 4.0) {
			step = 0.5;
		}
		QFont smallFont = font();
		smallFont.setPointSize(8);
		p.setFont(smallFont);

		for (double t = 0.0; t <= dur + 1e-4; t += step) {
			int x = static_cast<int>(std::round(timeToX(t)));
			p.setPen(QColor(110, 120, 138));
			p.drawLine(x, 16, x, 24);
			p.setPen(QColor(52, 58, 70));
			p.drawLine(x, 25, x, h - 2);
			p.setPen(QColor(210, 218, 232));
			p.drawText(x - 14, 2, 34, 14, Qt::AlignCenter, QString::number(t, 'f', step < 1.0 ? 2 : 0) + "s");
		}

		// Track center line
		const int trackY = 24 + (h - 24) / 2;
		p.setPen(QColor(76, 86, 106));
		p.drawLine(kTimelineLeftPad, trackY, w - kTimelineRightPad, trackY);

		// Keyframe markers
		if (m_clip) {
			for (int i = 0; i < static_cast<int>(m_clip->keyframes.size()); ++i) {
				const auto& kf = m_clip->keyframes[i];
				double kx = timeToX(kf.time);
				bool sel = (i == m_selectedKeyframe);

				QColor fill = (kf.interp == VentusAnim::InterpMode::Constant)
								  ? QColor(245, 166, 35)
								  : QColor(72, 196, 255);
				if (sel) {
					fill = QColor(255, 232, 66);
				}
				p.setBrush(fill);
				p.setPen(QPen(sel ? Qt::white : QColor(20, 24, 30), sel ? 1.8 : 1.2));

				if (kf.interp == VentusAnim::InterpMode::Constant) {
					p.drawRect(QRectF(kx - 6.0, trackY - 6.0, 12.0, 12.0));
				}
				else {
					QPolygonF poly;
					poly << QPointF(kx, trackY - 7.5)
						 << QPointF(kx + 7.5, trackY)
						 << QPointF(kx, trackY + 7.5)
						 << QPointF(kx - 7.5, trackY);
					p.drawPolygon(poly);
				}
			}
		}

		// Playhead
		double px = timeToX(m_playhead);
		p.setPen(QPen(QColor(235, 72, 72), 2.0));
		p.drawLine(QPointF(px, 0), QPointF(px, h));
		QPolygonF head;
		head << QPointF(px - 6.0, 0) << QPointF(px + 6.0, 0) << QPointF(px, 10.0);
		p.setBrush(QColor(235, 72, 72));
		p.setPen(Qt::NoPen);
		p.drawPolygon(head);
	}

	void mousePressEvent(QMouseEvent* ev) override
	{
		if (ev->button() != Qt::LeftButton || !m_clip) {
			return;
		}
		const double dur = std::max(0.05, m_clip->duration);
		const int trackW = std::max(1, width() - kTimelineLeftPad - kTimelineRightPad);
		const int trackY = 24 + (height() - 24) / 2;

		// Check if user clicked a keyframe diamond
		if (std::abs(ev->position().y() - trackY) <= 14.0) {
			for (int i = 0; i < static_cast<int>(m_clip->keyframes.size()); ++i) {
				double kx = kTimelineLeftPad + std::clamp(m_clip->keyframes[i].time / dur, 0.0, 1.0) * trackW;
				if (std::fabs(ev->position().x() - kx) <= 9.0) {
					m_draggingKeyframe = i;
					if (onSelectKeyframe) {
						onSelectKeyframe(i);
					}
					return;
				}
			}
		}

		m_scrubbing = true;
		double t = xToTime(ev->position().x());
		if (onScrub) {
			onScrub(t);
		}
	}

	void mouseMoveEvent(QMouseEvent* ev) override
	{
		if (m_draggingKeyframe >= 0) {
			double t = xToTime(ev->position().x());
			if (onMoveKeyframe) {
				onMoveKeyframe(m_draggingKeyframe, t);
			}
		}
		else if (m_scrubbing) {
			double t = xToTime(ev->position().x());
			if (onScrub) {
				onScrub(t);
			}
		}
	}

	void mouseReleaseEvent(QMouseEvent*) override
	{
		m_draggingKeyframe = -1;
		m_scrubbing = false;
	}

private:
	double xToTime(double x) const
	{
		const double dur = (m_clip && m_clip->duration > 0.05) ? m_clip->duration : 2.0;
		const int trackW = std::max(1, width() - kTimelineLeftPad - kTimelineRightPad);
		double frac = std::clamp((x - kTimelineLeftPad) / static_cast<double>(trackW), 0.0, 1.0);
		double t = frac * dur;
		// Snap to 1/30s grid
		return std::round(t * 30.0) / 30.0;
	}

	const VentusAnim::AnimationClip* m_clip = nullptr;
	double m_playhead = 0.0;
	int m_selectedKeyframe = -1;
	int m_draggingKeyframe = -1;
	bool m_scrubbing = false;
};

// ============================================================================
// AnimationEditorPane
// ============================================================================

AnimationEditorPane::AnimationEditorPane(QWidget* parent) : QWidget(parent)
{
	m_clip.name = "MyAnimation";
	m_clip.duration = 2.0;
	m_clip.fps = 30;
	m_clip.looped = true;

	// Seed an initial identity keyframe at t=0 so the user can start posing immediately
	VentusAnim::AnimKeyframe kf0;
	kf0.time = 0.0;
	kf0.interp = VentusAnim::InterpMode::Linear;
	m_clip.keyframes.push_back(kf0);
	m_selectedKeyframe = 0;

	m_playTimer = new QTimer(this);
	m_playTimer->setInterval(33);
	QObject::connect(m_playTimer, &QTimer::timeout, this, [this]() { onPlaybackTick(); });

	buildUi();
	m_timeline->setClip(&m_clip);
	m_timeline->setSelectedKeyframe(0);
	updateTimeLabel();
	updateKeyframeControls();
}

AnimationEditorPane::~AnimationEditorPane()
{
	stopPlayback();
	restoreRigPose();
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

	topRow->addSpacing(8);
	topRow->addWidget(new QLabel(QStringLiteral("Name:"), this));
	m_nameEdit = new QLineEdit(QString::fromStdString(m_clip.name), this);
	m_nameEdit->setMaximumWidth(140);
	QObject::connect(m_nameEdit, &QLineEdit::textChanged, this, [this](const QString& text) {
		m_clip.name = text.trimmed().toStdString();
	});
	topRow->addWidget(m_nameEdit);

	topRow->addSpacing(8);
	m_playBtn = new QPushButton(QStringLiteral("Play"), this);
	m_playBtn->setMinimumWidth(64);
	QObject::connect(m_playBtn, &QPushButton::clicked, this, [this]() { togglePlayPause(); });
	topRow->addWidget(m_playBtn);

	auto* stopBtn = new QPushButton(QStringLiteral("Stop"), this);
	QObject::connect(stopBtn, &QPushButton::clicked, this, [this]() { stopPlayback(); });
	topRow->addWidget(stopBtn);

	m_loopCheck = new QCheckBox(QStringLiteral("Loop"), this);
	m_loopCheck->setChecked(m_clip.looped);
	QObject::connect(m_loopCheck, &QCheckBox::toggled, this, [this](bool checked) { m_clip.looped = checked; });
	topRow->addWidget(m_loopCheck);

	topRow->addWidget(new QLabel(QStringLiteral("Length:"), this));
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
		m_timeline->update();
		updateTimeLabel();
	});
	topRow->addWidget(m_durationSpin);

	m_timeLabel = new QLabel(this);
	m_timeLabel->setMinimumWidth(92);
	topRow->addWidget(m_timeLabel);

	topRow->addStretch();

	auto* openBtn = new QPushButton(QStringLiteral("Open .vanim"), this);
	QObject::connect(openBtn, &QPushButton::clicked, this, [this]() { openVanim(); });
	topRow->addWidget(openBtn);

	auto* saveBtn = new QPushButton(QStringLiteral("Save .vanim"), this);
	QObject::connect(saveBtn, &QPushButton::clicked, this, [this]() { saveVanim(); });
	topRow->addWidget(saveBtn);

	auto* exportBtn = new QPushButton(QStringLiteral("Export .rbxm"), this);
	exportBtn->setToolTip(QStringLiteral("Compile to 2007-compatible .rbxm file"));
	QObject::connect(exportBtn, &QPushButton::clicked, this, [this]() { exportRbxm(false); });
	topRow->addWidget(exportBtn);

	auto* saveLocalBtn = new QPushButton(QStringLiteral("Save to content/"), this);
	saveLocalBtn->setToolTip(QStringLiteral("Compile to content/animations/<name>.rbxm for rbxasset://"));
	QObject::connect(saveLocalBtn, &QPushButton::clicked, this, [this]() { exportRbxm(true); });
	topRow->addWidget(saveLocalBtn);

	auto* publishBtn = new QPushButton(QStringLiteral("Publish (Asset ID)"), this);
	publishBtn->setStyleSheet(QStringLiteral("font-weight: bold;"));
	QObject::connect(publishBtn, &QPushButton::clicked, this, [this]() { publishToPortal(); });
	topRow->addWidget(publishBtn);

	root->addLayout(topRow);

	// --- Main Splitter: Left Joint List + Pose Controls | Right Timeline ---
	auto* splitter = new QSplitter(Qt::Horizontal, this);

	// Left panel: Joint list
	auto* jointBox = new QWidget(splitter);
	auto* jointLayout = new QVBoxLayout(jointBox);
	jointLayout->setContentsMargins(0, 0, 0, 0);
	jointLayout->setSpacing(4);
	jointLayout->addWidget(new QLabel(QStringLiteral("R6 Joints:"), jointBox));
	m_jointList = new QListWidget(jointBox);
	m_jointList->setMaximumWidth(170);
	QObject::connect(m_jointList, &QListWidget::currentTextChanged, this, [this](const QString& text) {
		m_selectedJoint = text.toStdString();
		syncSlidersFromCurrentPose();
	});
	jointLayout->addWidget(m_jointList);
	splitter->addWidget(jointBox);

	// Center panel: Pose sliders (Rotation + Position offset)
	auto* poseBox = new QWidget(splitter);
	auto* poseGrid = new QGridLayout(poseBox);
	poseGrid->setContentsMargins(4, 0, 4, 0);
	poseGrid->setSpacing(4);

	const char* rotLabels[3] = {"Rot X", "Rot Y", "Rot Z"};
	const char* posLabels[3] = {"Pos X", "Pos Y", "Pos Z"};

	for (int i = 0; i < 3; ++i) {
		poseGrid->addWidget(new QLabel(QString::fromLatin1(rotLabels[i]), poseBox), i, 0);
		m_rotSliders[i] = new QSlider(Qt::Horizontal, poseBox);
		m_rotSliders[i]->setRange(-1800, 1800); // 0.1 deg steps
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
		m_posSliders[i]->setRange(-500, 500); // 0.01 stud steps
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

	auto* resetRow = new QHBoxLayout();
	auto* resetJointBtn = new QPushButton(QStringLiteral("Reset Joint"), poseBox);
	QObject::connect(resetJointBtn, &QPushButton::clicked, this, [this]() {
		if (m_selectedJoint.empty()) {
			return;
		}
		m_currentPose[m_selectedJoint] = VentusAnim::JointPose{};
		syncSlidersFromCurrentPose();
		applyPoseMapToRig(m_currentPose);
	});
	resetRow->addWidget(resetJointBtn);

	auto* resetAllBtn = new QPushButton(QStringLiteral("Reset All Joints"), poseBox);
	QObject::connect(resetAllBtn, &QPushButton::clicked, this, [this]() {
		m_currentPose.clear();
		syncSlidersFromCurrentPose();
		applyPoseMapToRig(m_currentPose);
	});
	resetRow->addWidget(resetAllBtn);
	resetRow->addStretch();
	poseGrid->addLayout(resetRow, 3, 0, 1, 6);

	splitter->addWidget(poseBox);

	// Right panel: Keyframe toolbar + Timeline
	auto* timeBox = new QWidget(splitter);
	auto* timeLayout = new QVBoxLayout(timeBox);
	timeLayout->setContentsMargins(0, 0, 0, 0);
	timeLayout->setSpacing(4);

	auto* kfBar = new QHBoxLayout();
	kfBar->setSpacing(4);
	auto* addKeyBtn = new QPushButton(QStringLiteral("+ Keyframe"), timeBox);
	QObject::connect(addKeyBtn, &QPushButton::clicked, this, [this]() { addOrUpdateKeyframeAtPlayhead(); });
	kfBar->addWidget(addKeyBtn);

	m_deleteKeyBtn = new QPushButton(QStringLiteral("Delete Key"), timeBox);
	QObject::connect(m_deleteKeyBtn, &QPushButton::clicked, this, [this]() { deleteSelectedKeyframe(); });
	kfBar->addWidget(m_deleteKeyBtn);

	m_copyKeyBtn = new QPushButton(QStringLiteral("Copy"), timeBox);
	QObject::connect(m_copyKeyBtn, &QPushButton::clicked, this, [this]() { copySelectedKeyframe(); });
	kfBar->addWidget(m_copyKeyBtn);

	m_pasteKeyBtn = new QPushButton(QStringLiteral("Paste"), timeBox);
	QObject::connect(m_pasteKeyBtn, &QPushButton::clicked, this, [this]() { pasteKeyframeAtPlayhead(); });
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
	m_timeline->onSelectKeyframe = [this](int idx) {
		if (m_playing) {
			togglePlayPause();
		}
		selectKeyframe(idx, true);
	};
	m_timeline->onMoveKeyframe = [this](int idx, double newTime) { moveKeyframeTime(idx, newTime); };
	timeLayout->addWidget(m_timeline);

	splitter->addWidget(timeBox);
	splitter->setStretchFactor(0, 1);
	splitter->setStretchFactor(1, 2);
	splitter->setStretchFactor(2, 3);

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
			part->setParent(model.get());
			return part;
		};

		auto head = makePart("Head", G3D::Vector3(2.0f, 1.0f, 1.0f), G3D::Vector3(0.0f, 5.5f, 0.0f), RBX::BrickColor(24), false);
		auto torso = makePart("Torso", G3D::Vector3(2.0f, 2.0f, 1.0f), G3D::Vector3(0.0f, 4.0f, 0.0f), RBX::BrickColor(23), true);
		makePart("Left Arm", G3D::Vector3(1.0f, 2.0f, 1.0f), G3D::Vector3(-1.5f, 4.0f, 0.0f), RBX::BrickColor(24), false);
		makePart("Right Arm", G3D::Vector3(1.0f, 2.0f, 1.0f), G3D::Vector3(1.5f, 4.0f, 0.0f), RBX::BrickColor(24), false);
		makePart("Left Leg", G3D::Vector3(1.0f, 2.0f, 1.0f), G3D::Vector3(-0.5f, 2.0f, 0.0f), RBX::BrickColor(119), false);
		makePart("Right Leg", G3D::Vector3(1.0f, 2.0f, 1.0f), G3D::Vector3(0.5f, 2.0f, 0.0f), RBX::BrickColor(119), false);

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
	m_jointList->clear();

	{
		RBX::DataModel::Lock lock(dm);
		if (auto* hum = model->findFirstChildOfType<RBX::Humanoid>()) {
			// Ensure standard R6 joints exist if not built yet
			if (auto* torso = dynamic_cast<RBX::PartInstance*>(model->findFirstChildByName("Torso"))) {
				if (!torso->findFirstChildByName("Right Shoulder")) {
					hum->buildJoints();
				}
			}
		}

		// Collect all AutoJoints (Motor/Weld/Snap) inside the character
		std::vector<std::shared_ptr<RBX::AutoJoint>> found;
		model->visitDescendents([&found](const std::shared_ptr<RBX::Instance>& inst) {
			if (auto joint = std::dynamic_pointer_cast<RBX::AutoJoint>(inst)) {
				found.push_back(joint);
			}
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
			m_jointList->addItem(QString::fromStdString(j->getName()));
		}

		m_rigLabel->setText(QStringLiteral("Rig: %1 (%2 joints)")
								.arg(QString::fromStdString(model->getName()))
								.arg(m_boundJoints.size()));
	}

	if (m_jointList->count() > 0) {
		m_jointList->setCurrentRow(0);
	}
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
		j->setC0(bj.baseC0 * offset);
	}
	if (auto* ws = dm->getWorkspace()) {
		ws->raiseDrawChanged();
	}
}

void AnimationEditorPane::applyCurrentTimeToRig()
{
	m_currentPose.clear();
	for (const BoundJoint& bj : m_boundJoints) {
		m_currentPose[bj.name] = m_clip.evaluate(m_playhead, bj.name);
	}
	if (m_boundJoints.empty() && !m_selectedJoint.empty()) {
		m_currentPose[m_selectedJoint] = m_clip.evaluate(m_playhead, m_selectedJoint);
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

	// Auto-update keyframe if playhead is right on an existing keyframe
	int nearIdx = m_clip.findKeyframeNear(m_playhead, 0.015);
	if (nearIdx >= 0) {
		m_clip.keyframes[nearIdx].poses[m_selectedJoint] = p;
		m_selectedKeyframe = nearIdx;
		m_timeline->setSelectedKeyframe(nearIdx);
		updateKeyframeControls();
	}
}

void AnimationEditorPane::addOrUpdateKeyframeAtPlayhead()
{
	int idx = m_clip.findKeyframeNear(m_playhead, 0.015);
	if (idx >= 0) {
		m_clip.keyframes[idx].poses = m_currentPose;
		m_selectedKeyframe = idx;
	}
	else {
		VentusAnim::AnimKeyframe kf;
		kf.time = m_playhead;
		kf.interp = (m_interpCombo->currentIndex() == 1)
						? VentusAnim::InterpMode::Constant
						: VentusAnim::InterpMode::Linear;
		kf.poses = m_currentPose;
		m_clip.keyframes.push_back(std::move(kf));
		m_clip.sortKeyframes();
		m_selectedKeyframe = m_clip.findKeyframeNear(m_playhead, 0.015);
	}
	m_timeline->setSelectedKeyframe(m_selectedKeyframe);
	m_timeline->update();
	updateKeyframeControls();
}

void AnimationEditorPane::deleteSelectedKeyframe()
{
	if (m_selectedKeyframe < 0 || m_selectedKeyframe >= static_cast<int>(m_clip.keyframes.size())) {
		return;
	}
	m_clip.keyframes.erase(m_clip.keyframes.begin() + m_selectedKeyframe);
	m_selectedKeyframe = std::min(m_selectedKeyframe, static_cast<int>(m_clip.keyframes.size()) - 1);
	m_timeline->setSelectedKeyframe(m_selectedKeyframe);
	m_timeline->update();
	applyCurrentTimeToRig();
	updateKeyframeControls();
}

void AnimationEditorPane::copySelectedKeyframe()
{
	if (m_selectedKeyframe < 0 || m_selectedKeyframe >= static_cast<int>(m_clip.keyframes.size())) {
		return;
	}
	m_copiedKeyframe = m_clip.keyframes[m_selectedKeyframe];
	updateKeyframeControls();
}

void AnimationEditorPane::pasteKeyframeAtPlayhead()
{
	if (!m_copiedKeyframe.has_value()) {
		return;
	}
	VentusAnim::AnimKeyframe pasted = *m_copiedKeyframe;
	pasted.time = m_playhead;
	int idx = m_clip.findKeyframeNear(m_playhead, 0.015);
	if (idx >= 0) {
		m_clip.keyframes[idx] = std::move(pasted);
		m_selectedKeyframe = idx;
	}
	else {
		m_clip.keyframes.push_back(std::move(pasted));
		m_clip.sortKeyframes();
		m_selectedKeyframe = m_clip.findKeyframeNear(m_playhead, 0.015);
	}
	m_timeline->setSelectedKeyframe(m_selectedKeyframe);
	m_timeline->update();
	applyCurrentTimeToRig();
	updateKeyframeControls();
}

void AnimationEditorPane::onInterpChanged(int index)
{
	if (m_selectedKeyframe < 0 || m_selectedKeyframe >= static_cast<int>(m_clip.keyframes.size())) {
		return;
	}
	m_clip.keyframes[m_selectedKeyframe].interp =
		(index == 1) ? VentusAnim::InterpMode::Constant : VentusAnim::InterpMode::Linear;
	m_timeline->update();
}

void AnimationEditorPane::selectKeyframe(int index, bool movePlayhead)
{
	if (index < 0 || index >= static_cast<int>(m_clip.keyframes.size())) {
		m_selectedKeyframe = -1;
	}
	else {
		m_selectedKeyframe = index;
		if (movePlayhead) {
			m_playhead = m_clip.keyframes[index].time;
			m_timeline->setPlayhead(m_playhead);
			applyCurrentTimeToRig();
			updateTimeLabel();
		}
	}
	m_timeline->setSelectedKeyframe(m_selectedKeyframe);
	updateKeyframeControls();
}

void AnimationEditorPane::moveKeyframeTime(int index, double newTime)
{
	if (index < 0 || index >= static_cast<int>(m_clip.keyframes.size())) {
		return;
	}
	newTime = std::clamp(newTime, 0.0, m_clip.duration);
	m_clip.keyframes[index].time = newTime;
	m_clip.sortKeyframes();
	m_selectedKeyframe = m_clip.findKeyframeNear(newTime, 0.001);
	m_playhead = newTime;
	m_timeline->setPlayhead(m_playhead);
	m_timeline->setSelectedKeyframe(m_selectedKeyframe);
	m_timeline->update();
	applyCurrentTimeToRig();
	updateTimeLabel();
}

void AnimationEditorPane::setPlayheadTime(double t)
{
	m_playhead = std::clamp(t, 0.0, m_clip.duration);
	m_timeline->setPlayhead(m_playhead);
	m_selectedKeyframe = m_clip.findKeyframeNear(m_playhead, 0.015);
	m_timeline->setSelectedKeyframe(m_selectedKeyframe);
	applyCurrentTimeToRig();
	updateTimeLabel();
	updateKeyframeControls();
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
	if (m_timeline) {
		m_timeline->setPlayhead(0.0);
	}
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
	m_timeline->setPlayhead(m_playhead);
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
	bool hasSel = (m_selectedKeyframe >= 0 && m_selectedKeyframe < static_cast<int>(m_clip.keyframes.size()));
	m_deleteKeyBtn->setEnabled(hasSel);
	m_copyKeyBtn->setEnabled(hasSel);
	m_pasteKeyBtn->setEnabled(m_copiedKeyframe.has_value());
	m_interpCombo->setEnabled(hasSel);
	if (hasSel) {
		m_interpCombo->blockSignals(true);
		m_interpCombo->setCurrentIndex(
			m_clip.keyframes[m_selectedKeyframe].interp == VentusAnim::InterpMode::Constant ? 1 : 0
		);
		m_interpCombo->blockSignals(false);
	}
}

void AnimationEditorPane::openVanim()
{
	QString path = QFileDialog::getOpenFileName(
		this, QStringLiteral("Open Ventus Animation Project"), QString(), QStringLiteral("Ventus Animation (*.vanim);;JSON (*.json)")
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
	m_nameEdit->setText(QString::fromStdString(m_clip.name));
	m_durationSpin->setValue(m_clip.duration);
	m_loopCheck->setChecked(m_clip.looped);
	m_selectedKeyframe = m_clip.keyframes.empty() ? -1 : 0;
	m_timeline->setClip(&m_clip);
	m_timeline->setSelectedKeyframe(m_selectedKeyframe);
	setPlayheadTime(0.0);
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
	const QString assetUrl = obj.value("asset_url").toString();
	const QString luaSnippet = obj.value("lua_snippet").toString();

	// Result dialog with 1-click Copy Asset ID / Copy Lua Snippet
	QDialog resDlg(this);
	resDlg.setWindowTitle(QStringLiteral("Animation Published!"));
	resDlg.setMinimumWidth(480);
	auto* resLayout = new QVBoxLayout(&resDlg);

	resLayout->addWidget(new QLabel(QStringLiteral("<b>Published successfully!</b>")));
	resLayout->addWidget(new QLabel(QStringLiteral("Asset ID: <b>%1</b>").arg(assetId)));
	resLayout->addWidget(new QLabel(QStringLiteral("Asset URL: %1").arg(assetUrl)));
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
