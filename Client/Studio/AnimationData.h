#ifndef ANIMATIONDATA_H
#define ANIMATIONDATA_H

#include <QString>
#include <map>
#include <string>
#include <vector>

namespace VentusAnim {

enum class InterpMode
{
	Linear = 0,
	Constant = 1,
};

struct JointPose
{
	double px = 0.0;
	double py = 0.0;
	double pz = 0.0;
	double rx = 0.0; // degrees
	double ry = 0.0; // degrees
	double rz = 0.0; // degrees

	bool isIdentity() const;
};

struct AnimKeyframe
{
	double time = 0.0;
	InterpMode interp = InterpMode::Linear;
	std::map<std::string, JointPose> poses;
};

struct AnimationClip
{
	std::string name = "MyAnimation";
	double duration = 2.0;
	int fps = 30;
	bool looped = true;
	std::vector<AnimKeyframe> keyframes;

	void sortKeyframes();
	int findKeyframeNear(double time, double eps = 0.015) const;
	bool hasJointKeyAt(int kfIdx, const std::string& jointName) const;
	void setJointKey(double time, const std::string& jointName, const JointPose& pose, InterpMode interp = InterpMode::Linear);
	void removeJointKey(int kfIdx, const std::string& jointName);
	void pruneEmptyKeyframes();
	JointPose evaluate(double time, const std::string& jointName) const;
};

// Save/load editable .vanim project JSON
bool saveVanimFile(const QString& path, const AnimationClip& clip, QString* errorOut = nullptr);
bool loadVanimFile(const QString& path, AnimationClip& clipOut, QString* errorOut = nullptr);

// Compile keyframe clip into a self-contained 2007-compatible .rbxm (XML) Model
// containing pure 2007 Lua 5.1 playback runtime + embedded keyframe data.
std::string compileTo2007Rbxm(const AnimationClip& clip);

// Generate only the embedded 2007 Lua 5.1 runner script (also useful for testing)
std::string generate2007LuaRunner(const AnimationClip& clip);

} // namespace VentusAnim

#endif // ANIMATIONDATA_H
