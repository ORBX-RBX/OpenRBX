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
#include <optional>
#include <string>
#include <vector>

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;
class QSlider;
class QTimer;

namespace RBX {
class AutoJoint;
class DataModel;
class ModelInstance;
} // namespace RBX

class TimelineWidget;

class AnimationEditorPane : public QWidget, public CommandTarget
{
public:
	explicit AnimationEditorPane(QWidget* parent = nullptr);
	~AnimationEditorPane() override;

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

	// Rig binding & restoration
	void bindSelectedRig();
	void insertDummyR6Rig();
	void bindModelAsRig(const std::shared_ptr<RBX::DataModel>& dm, const std::shared_ptr<RBX::ModelInstance>& model);
	void restoreRigPose();
	void applyPoseMapToRig(const std::map<std::string, VentusAnim::JointPose>& poses);
	void applyCurrentTimeToRig();
	void syncSlidersFromCurrentPose();
	void onPoseSliderEdited();

	// Keyframe operations
	void addOrUpdateKeyframeAtPlayhead();
	void deleteSelectedKeyframe();
	void copySelectedKeyframe();
	void pasteKeyframeAtPlayhead();
	void onInterpChanged(int index);
	void selectKeyframe(int index, bool movePlayhead);
	void moveKeyframeTime(int index, double newTime);
	void setPlayheadTime(double t);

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

	VentusAnim::AnimationClip m_clip;
	std::optional<VentusAnim::AnimKeyframe> m_copiedKeyframe;
	std::map<std::string, VentusAnim::JointPose> m_currentPose;

	std::weak_ptr<RBX::DataModel> m_boundDataModel;
	std::weak_ptr<RBX::ModelInstance> m_boundRig;
	std::vector<BoundJoint> m_boundJoints;
	std::string m_selectedJoint;

	double m_playhead = 0.0;
	int m_selectedKeyframe = -1;
	bool m_playing = false;
	bool m_updatingSliders = false;

	QTimer* m_playTimer = nullptr;
	QElapsedTimer m_elapsed;

	// UI widgets
	QLabel* m_rigLabel = nullptr;
	QLineEdit* m_nameEdit = nullptr;
	QPushButton* m_playBtn = nullptr;
	QCheckBox* m_loopCheck = nullptr;
	QDoubleSpinBox* m_durationSpin = nullptr;
	QLabel* m_timeLabel = nullptr;

	QListWidget* m_jointList = nullptr;
	QSlider* m_rotSliders[3] = {nullptr, nullptr, nullptr};
	QDoubleSpinBox* m_rotSpins[3] = {nullptr, nullptr, nullptr};
	QSlider* m_posSliders[3] = {nullptr, nullptr, nullptr};
	QDoubleSpinBox* m_posSpins[3] = {nullptr, nullptr, nullptr};

	TimelineWidget* m_timeline = nullptr;
	QComboBox* m_interpCombo = nullptr;
	QPushButton* m_deleteKeyBtn = nullptr;
	QPushButton* m_copyKeyBtn = nullptr;
	QPushButton* m_pasteKeyBtn = nullptr;
};

#endif // ANIMATIONEDITORPANE_H
