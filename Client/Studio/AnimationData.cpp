#include "AnimationData.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <algorithm>
#include <cmath>
#include <iomanip>
#include <set>
#include <sstream>

namespace VentusAnim {

namespace {

constexpr double kDegToRad = 3.14159265358979323846 / 180.0;

std::string xmlEscape(const std::string& s)
{
	std::string out;
	out.reserve(s.size() + 32);
	for (char c : s) {
		switch (c) {
		case '&':
			out += "&amp;";
			break;
		case '<':
			out += "&lt;";
			break;
		case '>':
			out += "&gt;";
			break;
		case '"':
			out += "&quot;";
			break;
		default:
			out.push_back(c);
			break;
		}
	}
	return out;
}

std::string luaEscape(const std::string& s)
{
	std::string out;
	out.reserve(s.size() + 16);
	for (char c : s) {
		switch (c) {
		case '\\':
			out += "\\\\";
			break;
		case '"':
			out += "\\\"";
			break;
		case '\n':
			out += "\\n";
			break;
		case '\r':
			break;
		default:
			out.push_back(c);
			break;
		}
	}
	return out;
}

std::string fmtNum(double v)
{
	if (std::fabs(v) < 1e-6) {
		return "0";
	}
	std::ostringstream oss;
	oss << std::fixed << std::setprecision(4) << v;
	std::string s = oss.str();
	while (s.size() > 1 && s.back() == '0') {
		s.pop_back();
	}
	if (!s.empty() && s.back() == '.') {
		s.pop_back();
	}
	return s;
}

} // namespace

bool JointPose::isIdentity() const
{
	return std::fabs(px) < 1e-5 && std::fabs(py) < 1e-5 && std::fabs(pz) < 1e-5 &&
		   std::fabs(rx) < 1e-4 && std::fabs(ry) < 1e-4 && std::fabs(rz) < 1e-4;
}

void AnimationClip::sortKeyframes()
{
	std::sort(keyframes.begin(), keyframes.end(), [](const AnimKeyframe& a, const AnimKeyframe& b) {
		return a.time < b.time;
	});
}

int AnimationClip::findKeyframeNear(double time, double eps) const
{
	int best = -1;
	double bestDist = eps;
	for (int i = 0; i < static_cast<int>(keyframes.size()); ++i) {
		double d = std::fabs(keyframes[i].time - time);
		if (d <= bestDist) {
			bestDist = d;
			best = i;
		}
	}
	return best;
}

bool AnimationClip::hasJointKeyAt(int kfIdx, const std::string& jointName) const
{
	if (kfIdx < 0 || kfIdx >= static_cast<int>(keyframes.size())) {
		return false;
	}
	return keyframes[kfIdx].poses.find(jointName) != keyframes[kfIdx].poses.end();
}

void AnimationClip::setJointKey(double time, const std::string& jointName, const JointPose& pose, InterpMode interp)
{
	int idx = findKeyframeNear(time, 0.015);
	if (idx >= 0) {
		keyframes[idx].poses[jointName] = pose;
	}
	else {
		AnimKeyframe kf;
		kf.time = time;
		kf.interp = interp;
		kf.poses[jointName] = pose;
		keyframes.push_back(std::move(kf));
		sortKeyframes();
	}
}

void AnimationClip::removeJointKey(int kfIdx, const std::string& jointName)
{
	if (kfIdx < 0 || kfIdx >= static_cast<int>(keyframes.size())) {
		return;
	}
	keyframes[kfIdx].poses.erase(jointName);
	pruneEmptyKeyframes();
}

void AnimationClip::pruneEmptyKeyframes()
{
	keyframes.erase(
		std::remove_if(keyframes.begin(), keyframes.end(), [](const AnimKeyframe& kf) { return kf.poses.empty(); }),
		keyframes.end()
	);
}

JointPose AnimationClip::evaluate(double time, const std::string& jointName) const
{
	// Collect indices of keyframes that explicitly key this joint (true per-joint tracks!)
	std::vector<int> track;
	track.reserve(keyframes.size());
	for (int i = 0; i < static_cast<int>(keyframes.size()); ++i) {
		if (keyframes[i].poses.find(jointName) != keyframes[i].poses.end()) {
			track.push_back(i);
		}
	}
	if (track.empty()) {
		return JointPose{};
	}

	auto getPoseAt = [&](int idx) -> JointPose {
		return keyframes[idx].poses.at(jointName);
	};

	if (track.size() == 1 || time <= keyframes[track.front()].time) {
		return getPoseAt(track.front());
	}
	if (time >= keyframes[track.back()].time) {
		return getPoseAt(track.back());
	}

	for (size_t k = 0; k + 1 < track.size(); ++k) {
		const AnimKeyframe& a = keyframes[track[k]];
		const AnimKeyframe& b = keyframes[track[k + 1]];
		if (time >= a.time && time <= b.time) {
			JointPose pa = getPoseAt(track[k]);
			if (a.interp == InterpMode::Constant || (b.time - a.time) < 1e-6) {
				return pa;
			}
			JointPose pb = getPoseAt(track[k + 1]);
			double alpha = (time - a.time) / (b.time - a.time);
			JointPose out;
			out.px = pa.px + (pb.px - pa.px) * alpha;
			out.py = pa.py + (pb.py - pa.py) * alpha;
			out.pz = pa.pz + (pb.pz - pa.pz) * alpha;
			out.rx = pa.rx + (pb.rx - pa.rx) * alpha;
			out.ry = pa.ry + (pb.ry - pa.ry) * alpha;
			out.rz = pa.rz + (pb.rz - pa.rz) * alpha;
			return out;
		}
	}

	return getPoseAt(track.back());
}

bool saveVanimFile(const QString& path, const AnimationClip& clip, QString* errorOut)
{
	QJsonObject root;
	root["format"] = "ventus-anim-v1";
	root["name"] = QString::fromStdString(clip.name);
	root["duration"] = clip.duration;
	root["fps"] = clip.fps;
	root["looped"] = clip.looped;

	QJsonArray kfArr;
	for (const AnimKeyframe& kf : clip.keyframes) {
		QJsonObject kfObj;
		kfObj["time"] = kf.time;
		kfObj["interp"] = (kf.interp == InterpMode::Constant) ? "constant" : "linear";
		QJsonObject posesObj;
		for (const auto& [jname, p] : kf.poses) {
			QJsonArray arr;
			arr.append(p.px);
			arr.append(p.py);
			arr.append(p.pz);
			arr.append(p.rx);
			arr.append(p.ry);
			arr.append(p.rz);
			posesObj[QString::fromStdString(jname)] = arr;
		}
		kfObj["poses"] = posesObj;
		kfArr.append(kfObj);
	}
	root["keyframes"] = kfArr;

	QFile file(path);
	if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
		if (errorOut) {
			*errorOut = QStringLiteral("Could not open file for writing: ") + path;
		}
		return false;
	}
	file.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
	return true;
}

bool loadVanimFile(const QString& path, AnimationClip& clipOut, QString* errorOut)
{
	QFile file(path);
	if (!file.open(QIODevice::ReadOnly)) {
		if (errorOut) {
			*errorOut = QStringLiteral("Could not open file: ") + path;
		}
		return false;
	}
	QJsonParseError parseErr{};
	QJsonDocument doc = QJsonDocument::fromJson(file.readAll(), &parseErr);
	if (parseErr.error != QJsonParseError::NoError || !doc.isObject()) {
		if (errorOut) {
			*errorOut = QStringLiteral("Invalid .vanim JSON: ") + parseErr.errorString();
		}
		return false;
	}

	QJsonObject root = doc.object();
	AnimationClip loaded;
	loaded.name = root.value("name").toString("MyAnimation").toStdString();
	loaded.duration = std::max(0.1, root.value("duration").toDouble(2.0));
	loaded.fps = std::clamp(root.value("fps").toInt(30), 5, 60);
	loaded.looped = root.value("looped").toBool(true);

	QJsonArray kfArr = root.value("keyframes").toArray();
	for (const QJsonValue& val : kfArr) {
		if (!val.isObject()) {
			continue;
		}
		QJsonObject kfObj = val.toObject();
		AnimKeyframe kf;
		kf.time = std::max(0.0, kfObj.value("time").toDouble(0.0));
		kf.interp = (kfObj.value("interp").toString("linear") == "constant")
						? InterpMode::Constant
						: InterpMode::Linear;
		QJsonObject posesObj = kfObj.value("poses").toObject();
		for (auto it = posesObj.begin(); it != posesObj.end(); ++it) {
			QJsonArray arr = it.value().toArray();
			if (arr.size() >= 6) {
				JointPose p;
				p.px = arr[0].toDouble();
				p.py = arr[1].toDouble();
				p.pz = arr[2].toDouble();
				p.rx = arr[3].toDouble();
				p.ry = arr[4].toDouble();
				p.rz = arr[5].toDouble();
				kf.poses[it.key().toStdString()] = p;
			}
		}
		loaded.keyframes.push_back(std::move(kf));
	}
	loaded.sortKeyframes();
	clipOut = std::move(loaded);
	return true;
}

std::string generate2007LuaRunner(const AnimationClip& clipIn)
{
	AnimationClip clip = clipIn;
	clip.sortKeyframes();

	// Collect all joint names referenced by keyframes
	std::set<std::string> jointSet;
	for (const AnimKeyframe& kf : clip.keyframes) {
		for (const auto& [jname, _] : kf.poses) {
			jointSet.insert(jname);
		}
	}
	if (jointSet.empty()) {
		jointSet = {"RootJoint", "Neck", "Right Shoulder", "Left Shoulder", "Right Hip", "Left Hip"};
	}

	std::ostringstream lua;
	lua << "-- Ventus 2007 Keyframe Animation Runtime (Lua 5.1 compatible)\n";
	lua << "-- Generated by Ventus Studio Animation Editor\n";
	lua << "local model = script.Parent\n";
	lua << "local DURATION = " << fmtNum(std::max(0.05, clip.duration)) << "\n";
	lua << "local DEFAULT_LOOP = " << (clip.looped ? "true" : "false") << "\n";
	lua << "local STEP_DT = " << fmtNum(1.0 / std::clamp(clip.fps, 10, 60)) << "\n\n";

	lua << "local JOINTS = {\n";
	for (const std::string& j : jointSet) {
		lua << "\t\"" << luaEscape(j) << "\",\n";
	}
	lua << "}\n\n";

	lua << "-- Keyframes: { t = seconds, m = 0 (Linear) | 1 (Constant), p = { [joint] = {px,py,pz,rx,ry,rz(rad)} } }\n";
	lua << "local KEYFRAMES = {\n";
	for (const AnimKeyframe& kf : clip.keyframes) {
		lua << "\t{ t = " << fmtNum(kf.time) << ", m = " << (kf.interp == InterpMode::Constant ? "1" : "0") << ", p = {\n";
		for (const auto& [j, p] : kf.poses) {
			lua << "\t\t[\"" << luaEscape(j) << "\"] = {"
				<< fmtNum(p.px) << "," << fmtNum(p.py) << "," << fmtNum(p.pz) << ","
				<< fmtNum(p.rx * kDegToRad) << "," << fmtNum(p.ry * kDegToRad) << "," << fmtNum(p.rz * kDegToRad)
				<< "},\n";
		}
		lua << "\t} },\n";
	}
	lua << "}\n\n";

	// Pure 2007 Lua 5.1 per-joint track evaluator (no task.wait, no +=, no CFrame.Angles)
	lua << "local function findJointInChar(char, name)\n";
	lua << "\tlocal hrp = char:findFirstChild(\"HumanoidRootPart\")\n";
	lua << "\tif hrp then\n";
	lua << "\t\tlocal j = hrp:findFirstChild(name)\n";
	lua << "\t\tif j then return j end\n";
	lua << "\tend\n";
	lua << "\tlocal torso = char:findFirstChild(\"Torso\")\n";
	lua << "\tif torso then\n";
	lua << "\t\tlocal j = torso:findFirstChild(name)\n";
	lua << "\t\tif j then return j end\n";
	lua << "\tend\n";
	lua << "\tlocal children = char:getChildren()\n";
	lua << "\tfor i = 1, #children do\n";
	lua << "\t\tlocal c = children[i]\n";
	lua << "\t\tlocal j = c:findFirstChild(name)\n";
	lua << "\t\tif j then return j end\n";
	lua << "\tend\n";
	lua << "\treturn nil\n";
	lua << "end\n\n";

	lua << "local function evalPose(t, jname)\n";
	lua << "\tlocal prevKf = nil\n";
	lua << "\tlocal nextKf = nil\n";
	lua << "\tlocal firstKf = nil\n";
	lua << "\tlocal lastKf = nil\n";
	lua << "\tfor i = 1, #KEYFRAMES do\n";
	lua << "\t\tlocal kf = KEYFRAMES[i]\n";
	lua << "\t\tif kf.p[jname] ~= nil then\n";
	lua << "\t\t\tif firstKf == nil then firstKf = kf end\n";
	lua << "\t\t\tlastKf = kf\n";
	lua << "\t\t\tif kf.t <= t then\n";
	lua << "\t\t\t\tprevKf = kf\n";
	lua << "\t\t\telseif nextKf == nil then\n";
	lua << "\t\t\t\tnextKf = kf\n";
	lua << "\t\t\tend\n";
	lua << "\t\tend\n";
	lua << "\tend\n";
	lua << "\tif firstKf == nil then return 0,0,0,0,0,0 end\n";
	lua << "\tif prevKf == nil then\n";
	lua << "\t\tlocal p = firstKf.p[jname]\n";
	lua << "\t\treturn p[1], p[2], p[3], p[4], p[5], p[6]\n";
	lua << "\tend\n";
	lua << "\tif nextKf == nil or prevKf.m == 1 or (nextKf.t - prevKf.t) <= 0.0001 then\n";
	lua << "\t\tlocal p = prevKf.p[jname]\n";
	lua << "\t\treturn p[1], p[2], p[3], p[4], p[5], p[6]\n";
	lua << "\tend\n";
	lua << "\tlocal pa = prevKf.p[jname]\n";
	lua << "\tlocal pb = nextKf.p[jname]\n";
	lua << "\tlocal k = (t - prevKf.t) / (nextKf.t - prevKf.t)\n";
	lua << "\treturn pa[1]+(pb[1]-pa[1])*k, pa[2]+(pb[2]-pa[2])*k, pa[3]+(pb[3]-pa[3])*k,\n";
	lua << "\t       pa[4]+(pb[4]-pa[4])*k, pa[5]+(pb[5]-pa[5])*k, pa[6]+(pb[6]-pa[6])*k\n";
	lua << "end\n\n";

	lua << "local function playOnCharacter(char)\n";
	lua << "\tif not char or not char:findFirstChild(\"Torso\") then return end\n";
	lua << "\tlocal joints = {}\n";
	lua << "\tlocal baseC0 = {}\n";
	lua << "\tlocal origVel = {}\n";
	lua << "\tfor i = 1, #JOINTS do\n";
	lua << "\t\tlocal jname = JOINTS[i]\n";
	lua << "\t\tlocal j = findJointInChar(char, jname)\n";
	lua << "\t\tif j then\n";
	lua << "\t\t\tjoints[jname] = j\n";
	lua << "\t\t\tbaseC0[jname] = j.C0\n";
	lua << "\t\t\tpcall(function()\n";
	lua << "\t\t\t\tif j.className == \"Motor\" then\n";
	lua << "\t\t\t\t\torigVel[jname] = j.MaxVelocity\n";
	lua << "\t\t\t\t\tj.MaxVelocity = 0\n";
	lua << "\t\t\t\t\tj.DesiredAngle = 0\n";
	lua << "\t\t\t\t\tj.CurrentAngle = 0\n";
	lua << "\t\t\t\tend\n";
	lua << "\t\t\tend)\n";
	lua << "\t\tend\n";
	lua << "\tend\n\n";

	lua << "\tlocal playingVal = model:findFirstChild(\"Playing\")\n";
	lua << "\tlocal loopedVal = model:findFirstChild(\"Looped\")\n";
	lua << "\tlocal speedVal = model:findFirstChild(\"Speed\")\n";
	lua << "\tlocal lastPose = {}\n";
	lua << "\tlocal t = 0\n";
	lua << "\twhile model.Parent == char and char.Parent ~= nil do\n";
	lua << "\t\tlocal isPlaying = true\n";
	lua << "\t\tif playingVal then isPlaying = playingVal.Value end\n";
	lua << "\t\tlocal isLooped = DEFAULT_LOOP\n";
	lua << "\t\tif loopedVal then isLooped = loopedVal.Value end\n";
	lua << "\t\tlocal spd = 1\n";
	lua << "\t\tif speedVal and speedVal.Value > 0 then spd = speedVal.Value end\n";
	lua << "\t\tif isPlaying then\n";
	lua << "\t\t\tfor i = 1, #JOINTS do\n";
	lua << "\t\t\t\tlocal jname = JOINTS[i]\n";
	lua << "\t\t\t\tlocal j = joints[jname]\n";
	lua << "\t\t\t\tif j and j.Parent ~= nil then\n";
	lua << "\t\t\t\t\tlocal px, py, pz, rx, ry, rz = evalPose(t, jname)\n";
	lua << "\t\t\t\t\tlocal prev = lastPose[jname]\n";
	lua << "\t\t\t\t\tif not prev or math.abs(px - prev[1]) > 1e-4 or math.abs(py - prev[2]) > 1e-4 or math.abs(pz - prev[3]) > 1e-4 or math.abs(rx - prev[4]) > 1e-4 or math.abs(ry - prev[5]) > 1e-4 or math.abs(rz - prev[6]) > 1e-4 then\n";
	lua << "\t\t\t\t\t\tlastPose[jname] = {px, py, pz, rx, ry, rz}\n";
	lua << "\t\t\t\t\t\tj.C0 = baseC0[jname] * CFrame.new(px, py, pz) * CFrame.fromEulerAnglesXYZ(rx, ry, rz)\n";
	lua << "\t\t\t\t\tend\n";
	lua << "\t\t\t\tend\n";
	lua << "\t\t\tend\n";
	lua << "\t\t\tlocal dt = wait(STEP_DT)\n";
	lua << "\t\t\tif not dt or dt <= 0 then dt = STEP_DT end\n";
	lua << "\t\t\tt = t + dt * spd\n";
	lua << "\t\t\tif t > DURATION then\n";
	lua << "\t\t\t\tif isLooped then\n";
	lua << "\t\t\t\t\tt = t - DURATION\n";
	lua << "\t\t\t\telse\n";
	lua << "\t\t\t\t\tbreak\n";
	lua << "\t\t\t\tend\n";
	lua << "\t\t\tend\n";
	lua << "\t\telse\n";
	lua << "\t\t\twait(0.05)\n";
	lua << "\t\tend\n";
	lua << "\tend\n\n";

	lua << "\t-- Restore original joint C0 and Motor MaxVelocity cleanly\n";
	lua << "\tfor i = 1, #JOINTS do\n";
	lua << "\t\tlocal jname = JOINTS[i]\n";
	lua << "\t\tlocal j = joints[jname]\n";
	lua << "\t\tif j and j.Parent ~= nil then\n";
	lua << "\t\t\tpcall(function()\n";
	lua << "\t\t\t\tj.C0 = baseC0[jname]\n";
	lua << "\t\t\t\tif origVel[jname] ~= nil then\n";
	lua << "\t\t\t\t\tj.MaxVelocity = origVel[jname]\n";
	lua << "\t\t\t\tend\n";
	lua << "\t\t\tend)\n";
	lua << "\t\tend\n";
	lua << "\tend\n";
	lua << "end\n\n";

	lua << "local activeChar = nil\n";
	lua << "local function tryStart()\n";
	lua << "\tlocal p = model.Parent\n";
	lua << "\tif p and p ~= activeChar and p:findFirstChild(\"Torso\") and p:findFirstChild(\"Humanoid\") then\n";
	lua << "\t\tactiveChar = p\n";
	lua << "\t\tplayOnCharacter(p)\n";
	lua << "\t\tif activeChar == p then activeChar = nil end\n";
	lua << "\tend\n";
	lua << "end\n\n";

	lua << "model.AncestryChanged:connect(function()\n";
	lua << "\ttryStart()\n";
	lua << "end)\n";
	lua << "tryStart()\n";

	return lua.str();
}

std::string compileTo2007Rbxm(const AnimationClip& clip)
{
	std::string safeName = clip.name.empty() ? "VentusAnimation" : clip.name;
	std::string luaSource = generate2007LuaRunner(clip);

	std::ostringstream meta;
	meta << "format=ventus-2007-v1;name=" << safeName
		 << ";duration=" << fmtNum(clip.duration)
		 << ";fps=" << clip.fps
		 << ";looped=" << (clip.looped ? "1" : "0")
		 << ";keyframes=" << clip.keyframes.size();

	std::ostringstream xml;
	xml << "<roblox xmlns:xmime=\"http://www.w3.org/2005/05/xmlmime\" "
		<< "xmlns:xsi=\"http://www.w3.org/2001/XMLSchema-instance\" "
		<< "xsi:noNamespaceSchemaLocation=\"http://www.roblox.com/roblox.xsd\" version=\"4\">\n";
	xml << "\t<External>null</External>\n";
	xml << "\t<External>nil</External>\n";
	xml << "\t<Item class=\"Model\" referent=\"RBX0\">\n";
	xml << "\t\t<Properties>\n";
	xml << "\t\t\t<string name=\"Name\">" << xmlEscape(safeName) << "</string>\n";
	xml << "\t\t\t<bool name=\"archivable\">true</bool>\n";
	xml << "\t\t</Properties>\n";

	xml << "\t\t<Item class=\"StringValue\" referent=\"RBX1\">\n";
	xml << "\t\t\t<Properties>\n";
	xml << "\t\t\t\t<string name=\"Name\">VentusAnimMeta</string>\n";
	xml << "\t\t\t\t<string name=\"Value\">" << xmlEscape(meta.str()) << "</string>\n";
	xml << "\t\t\t\t<bool name=\"archivable\">true</bool>\n";
	xml << "\t\t\t</Properties>\n";
	xml << "\t\t</Item>\n";

	xml << "\t\t<Item class=\"BoolValue\" referent=\"RBX2\">\n";
	xml << "\t\t\t<Properties>\n";
	xml << "\t\t\t\t<string name=\"Name\">Playing</string>\n";
	xml << "\t\t\t\t<bool name=\"Value\">true</bool>\n";
	xml << "\t\t\t\t<bool name=\"archivable\">true</bool>\n";
	xml << "\t\t\t</Properties>\n";
	xml << "\t\t</Item>\n";

	xml << "\t\t<Item class=\"BoolValue\" referent=\"RBX3\">\n";
	xml << "\t\t\t<Properties>\n";
	xml << "\t\t\t\t<string name=\"Name\">Looped</string>\n";
	xml << "\t\t\t\t<bool name=\"Value\">" << (clip.looped ? "true" : "false") << "</bool>\n";
	xml << "\t\t\t\t<bool name=\"archivable\">true</bool>\n";
	xml << "\t\t\t</Properties>\n";
	xml << "\t\t</Item>\n";

	xml << "\t\t<Item class=\"NumberValue\" referent=\"RBX4\">\n";
	xml << "\t\t\t<Properties>\n";
	xml << "\t\t\t\t<string name=\"Name\">Speed</string>\n";
	xml << "\t\t\t\t<double name=\"Value\">1</double>\n";
	xml << "\t\t\t\t<bool name=\"archivable\">true</bool>\n";
	xml << "\t\t\t</Properties>\n";
	xml << "\t\t</Item>\n";

	xml << "\t\t<Item class=\"Script\" referent=\"RBX5\">\n";
	xml << "\t\t\t<Properties>\n";
	xml << "\t\t\t\t<bool name=\"Disabled\">false</bool>\n";
	xml << "\t\t\t\t<string name=\"Name\">VentusAnimRunner</string>\n";
	xml << "\t\t\t\t<string name=\"Source\">" << xmlEscape(luaSource) << "</string>\n";
	xml << "\t\t\t\t<bool name=\"archivable\">true</bool>\n";
	xml << "\t\t\t</Properties>\n";
	xml << "\t\t</Item>\n";

	xml << "\t</Item>\n";
	xml << "</roblox>\n";
	return xml.str();
}

} // namespace VentusAnim
