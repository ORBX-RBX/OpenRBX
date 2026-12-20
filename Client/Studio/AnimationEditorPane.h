#ifndef ANIMATIONEDITORPANE_H
#define ANIMATIONEDITORPANE_H

#include "AnimationData.h"
#include "Command.h"

#include <G3D/CoordinateFrame.h>
#include <QElapsedTimer>
#include <QWidget>
#include <functional>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <utility>
#include <vector>

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QKeyEvent;
class QLabel;
class QLineEdit;
class QPushButton;
class QTimer;

namespace RBX {
class AutoJoint;
class DataModel;
class ModelInstance;
} // namespace RBX

class TimelineWidget;

struct SelectedKeyRef
{
	std::string joint;
	double time = 0.0;

	bool operator<(const SelectedKeyRef& o) const
	{
		if (joint != o.joint) {
			return joint < o.joint;
		}
		return time < o.time - 1e-4;
	}
};

struct CopiedKeyEntry
{
	std::string joint;
	double relTime = 0.0;
	VentusAnim::InterpMode interp = VentusAnim::InterpMode::Linear;
	VentusAnim::JointPose pose;
};

class AnimationEditorPane : public QWidget, public CommandTarget
{
public:
	explicit AnimationEditorPane(QWidget* parent = nullptr);
	~AnimationEditorPane() override;

protected:
	void keyPressEvent(QKeyEvent* event) override;
	void hideEvent(QHideEvent* event) override;

private:
	struct BoundJoint
	{
		std::string name;
		std::weak_ptr<RBX::AutoJoint> joint;
		G3D::CoordinateFrame baseC0;
		bool isMotor = false;
		float origMaxVelocity = 0.1f;
	};

	void buildUi();
	std::shared_ptr<RBX::DataModel> activeDataModel() const;
	std::vector<std::string> trackJointNames() const;

	// Rig binding & restoration
	void bindSelectedRig();
	void insertDummyR6Rig();
	void bindModelAsRig(const std::shared_ptr<RBX::DataModel>& dm, const std::shared_ptr<RBX::ModelInstance>& model);
	void restoreRigPose();
	void applyPoseMapToRig(const std::map<std::string, VentusAnim::JointPose>& poses);
	void applyCurrentTimeToRig();
	void syncSlidersFromCurrentPose();
	void selectJoint(const std::string& jointName);
	void pollViewportSelection();
	void installGizmo();
	void removeGizmo();
	void setGizmoMode(int mode); // 0 = off, 1 = rotate, 2 = move
	void onGizmoPoseChanged(const std::string& jointName, double rx, double ry, double rz, double px, double py, double pz, bool commitKey);
	bool queryActiveJointPivot(G3D::CoordinateFrame& outPivotCF, G3D::Matrix3& outJointBasis, std::string& outJointName) const;

	// Keyframe operations (multi-select & per-joint)
	void newAnimation();
	void addKeyAtPlayheadForSelectedJoint();
	void addKeyAtPlayheadForAllJoints();
	void deleteSelectedKeys();
	void copySelectedKeys();
	void pasteCopiedKeysAtPlayhead();
	void selectAllKeys();
	void onInterpChanged(int index);
	void moveSelectedKeysByDelta(double deltaTime);
	void setPlayheadTime(double t);
	void jumpToAdjacentKeyframe(int dir);

	// Playback
	void togglePlayPause();
	void stopPlayback();
	void onPlaybackTick();

	// Save / Load / Export / Publish
	void openVanim();
	void saveVanim();
	void exportRbxm(bool toContentFolder);
	void publishToPortal();

	void updateTimeLabel();
	void updateKeyframeControls();
	void refreshTimeline();

	VentusAnim::AnimationClip m_clip;
	std::set<SelectedKeyRef> m_selectedKeys;
	std::vector<CopiedKeyEntry> m_copiedKeys;
	std::map<std::string, VentusAnim::JointPose> m_currentPose;

	std::weak_ptr<RBX::DataModel> m_boundDataModel;
	std::weak_ptr<RBX::ModelInstance> m_boundRig;
	std::vector<BoundJoint> m_boundJoints;
	std::string m_selectedJoint;

	double m_playhead = 0.0;
	bool m_playing = false;
	bool m_autoKey = true;
	int m_gizmoMode = 0; // 0 = off, 1 = rotate, 2 = move
	double m_angleSnapDeg = 0.0;

	QTimer* m_playTimer = nullptr;
	QTimer* m_selSyncTimer = nullptr;
	QElapsedTimer m_elapsed;

	// UI widgets
	QLabel* m_rigLabel = nullptr;
	QLabel* m_jointLabel = nullptr;
	QLabel* m_poseReadout = nullptr;
	QLineEdit* m_nameEdit = nullptr;
	QPushButton* m_playBtn = nullptr;
	QPushButton* m_loopBtn = nullptr;
	QPushButton* m_gizmoBtn = nullptr;
	QPushButton* m_moveGizmoBtn = nullptr;
	QComboBox* m_snapCombo = nullptr;
	QCheckBox* m_autoKeyCheck = nullptr;
	QDoubleSpinBox* m_durationSpin = nullptr;
	QLabel* m_timeLabel = nullptr;

	TimelineWidget* m_timeline = nullptr;
	QComboBox* m_interpCombo = nullptr;
	QPushButton* m_deleteKeyBtn = nullptr;
	QPushButton* m_copyKeyBtn = nullptr;
	QPushButton* m_pasteKeyBtn = nullptr;
};

#endif // ANIMATIONEDITORPANE_H
