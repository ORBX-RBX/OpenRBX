#include "v8datamodel/CharacterAppearance.h"

#include "util/ContentProvider.h"
#include "util/NormalId.h"
#include "util/standardout.h"
#include "v8datamodel/Decal.h"
#include "v8datamodel/ModelInstance.h"
#include "v8datamodel/PartInstance.h"

#include <G3D/GImage.h>
#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

namespace RBX {

const char sShirt[] = "Shirt";

const char sPants[] = "Pants";

const char sShirtGraphic[] = "ShirtGraphic";

using namespace Reflection;

BoundProp<TextureId, 1> ShirtGraphic::prop_Graphic(
	"Graphic", "Appearance", &ShirtGraphic::graphic, &ShirtGraphic::dataChanged
);

BoundProp<BrickColor, 1> Shirt::prop_leftSleeveColor(
	"LeftSleeveColor", "Appearance", &Shirt::leftSleeveColor, &Shirt::dataChanged
);

BoundProp<BrickColor, 1> Shirt::prop_rightSleeveColor(
	"RightSleeveColor", "Appearance", &Shirt::rightSleeveColor, &Shirt::dataChanged
);

BoundProp<BrickColor, 1> Shirt::prop_torsoColor("TorsoColor", "Appearance", &Shirt::torsoColor, &Shirt::dataChanged);

BoundProp<TextureId, 1> Shirt::prop_ShirtTemplate(
	"ShirtTemplate", "Appearance", &Shirt::shirtTemplate, &Shirt::dataChanged
);

BoundProp<TextureId, 1> Pants::prop_PantsTemplate(
	"PantsTemplate", "Appearance", &Pants::pantsTemplate, &Pants::dataChanged
);

const char sSkin[] = "Skin";

BoundProp<BrickColor, 1> Skin::prop_skinColor("SkinColor", "Appearance", &Skin::skinColor, &Skin::dataChanged);

const char sBodyColors[] = "BodyColors";

BoundProp<BrickColor, 1> BodyColors::prop_HeadColor(
	"HeadColor", "Appearance", &BodyColors::headColor, &BodyColors::dataChanged
);

BoundProp<BrickColor, 1> BodyColors::prop_LeftArmColor(
	"LeftArmColor", "Appearance", &BodyColors::leftArmColor, &BodyColors::dataChanged
);

BoundProp<BrickColor, 1> BodyColors::prop_RightArmColor(
	"RightArmColor", "Appearance", &BodyColors::rightArmColor, &BodyColors::dataChanged
);

BoundProp<BrickColor, 1> BodyColors::prop_TorsoColor(
	"TorsoColor", "Appearance", &BodyColors::torsoColor, &BodyColors::dataChanged
);

BoundProp<BrickColor, 1> BodyColors::prop_LeftLegColor(
	"LeftLegColor", "Appearance", &BodyColors::leftLegColor, &BodyColors::dataChanged
);

BoundProp<BrickColor, 1> BodyColors::prop_RightLegColor(
	"RightLegColor", "Appearance", &BodyColors::rightLegColor, &BodyColors::dataChanged
);

namespace {

struct FaceCrop
{
	NormalId face;
	const char* suffix;
	int x;
	int y;
	int w;
	int h;
};

static const FaceCrop kTorsoCrops[6] = {
	{NORM_Z_NEG, "Front",  231, 74,  128, 128},
	{NORM_Z,     "Back",   427, 74,  128, 128},
	{NORM_Y,     "Top",    231, 8,   128, 64},
	{NORM_Y_NEG, "Bottom", 231, 204, 128, 64},
	{NORM_X,     "Right",  165, 74,  64,  128},
	{NORM_X_NEG, "Left",   361, 74,  64,  128},
};

static const FaceCrop kRightLimbCrops[6] = {
	{NORM_Z_NEG, "Front",  217, 355, 64, 128},
	{NORM_Z,     "Back",   85,  355, 64, 128},
	{NORM_X,     "Right",  151, 355, 64, 128},
	{NORM_X_NEG, "Left",   19,  355, 64, 128},
	{NORM_Y,     "Top",    217, 289, 64, 64},
	{NORM_Y_NEG, "Bottom", 217, 485, 64, 64},
};

static const FaceCrop kLeftLimbCrops[6] = {
	{NORM_Z_NEG, "Front",  308, 355, 64, 128},
	{NORM_Z,     "Back",   440, 355, 64, 128},
	{NORM_X_NEG, "Left",   374, 355, 64, 128},
	{NORM_X,     "Right",  506, 355, 64, 128},
	{NORM_Y,     "Top",    308, 289, 64, 64},
	{NORM_Y_NEG, "Bottom", 308, 485, 64, 64},
};

uint64_t fnv1a64(const std::string& s)
{
	uint64_t h = 14695981039346656037ULL;
	for (unsigned char c : s) {
		h ^= c;
		h *= 1099511628211ULL;
	}
	return h;
}

std::string hexHash(const std::string& s)
{
	std::ostringstream oss;
	oss << std::hex << fnv1a64(s);
	return oss.str();
}

void setOrCreateClothingDecal(PartInstance* part, const std::string& decalName, NormalId face, const TextureId& tex)
{
	if (!part) {
		return;
	}
	if (Decal* existing = dynamic_cast<Decal*>(part->findFirstChildByName(decalName))) {
		if (existing->getFace() != face) {
			existing->setFace(face);
		}
		if (existing->getTexture() != tex) {
			existing->setTexture(tex);
		}
		return;
	}
	std::shared_ptr<Decal> decal = Creatable<Instance>::create<Decal>();
	decal->setName(decalName);
	decal->setFace(face);
	decal->setTexture(tex);
	decal->setParent(part);
}

void applyCachedPartCrops(
	PartInstance* part,
	const FaceCrop (&crops)[6],
	const std::filesystem::path& cacheDir,
	const std::string& hashPrefix,
	const char* partSlug,
	const char* decalPrefix
)
{
	if (!part) {
		return;
	}
	for (const FaceCrop& c : crops) {
		const std::filesystem::path outPath =
			cacheDir / (hashPrefix + "_" + partSlug + "_" + c.suffix + ".png");
		if (!std::filesystem::exists(outPath)) {
			continue;
		}
		const std::string fileUrl = "file://" + outPath.generic_string();
		setOrCreateClothingDecal(part, std::string(decalPrefix) + c.suffix, c.face, TextureId(fileUrl));
	}
}

void applyPartCrops(
	PartInstance* part,
	const G3D::GImage& src,
	const FaceCrop (&crops)[6],
	const std::filesystem::path& cacheDir,
	const std::string& hashPrefix,
	const char* partSlug,
	const char* decalPrefix
)
{
	if (!part || src.width <= 0 || src.height <= 0 || (src.channels != 3 && src.channels != 4)) {
		return;
	}

	const double sx = static_cast<double>(src.width) / 585.0;
	const double sy = static_cast<double>(src.height) / 559.0;

	for (const FaceCrop& c : crops) {
		const int rx = std::clamp(static_cast<int>(c.x * sx), 0, src.width - 1);
		const int ry = std::clamp(static_cast<int>(c.y * sy), 0, src.height - 1);
		const int rw = std::clamp(static_cast<int>(c.w * sx), 1, src.width - rx);
		const int rh = std::clamp(static_cast<int>(c.h * sy), 1, src.height - ry);

		const std::filesystem::path outPath =
			cacheDir / (hashPrefix + "_" + partSlug + "_" + c.suffix + ".png");

		if (!std::filesystem::exists(outPath)) {
			G3D::GImage out(rw, rh, 4);
			bool hasOpaquePixel = false;
			const bool rotate180 = (c.face == NORM_Y_NEG);
			for (int y = 0; y < rh; ++y) {
				const int srcY = rotate180 ? (rh - 1 - y) : y;
				for (int x = 0; x < rw; ++x) {
					const int srcX = rotate180 ? (rw - 1 - x) : x;
					const int srcIdx = ((ry + srcY) * src.width + (rx + srcX)) * src.channels;
					const int dstIdx = (y * rw + x) * 4;
					out.byte()[dstIdx + 0] = src.byte()[srcIdx + 0];
					out.byte()[dstIdx + 1] = src.byte()[srcIdx + 1];
					out.byte()[dstIdx + 2] = src.byte()[srcIdx + 2];
					const uint8_t a = (src.channels == 4) ? src.byte()[srcIdx + 3] : 255;
					out.byte()[dstIdx + 3] = a;
					if (a > 0) {
						hasOpaquePixel = true;
					}
				}
			}
			if (!hasOpaquePixel) {
				continue;
			}
			try {
				out.save(outPath.string(), G3D::GImage::PNG);
			}
			catch (...) {
				continue;
			}
		}

		const std::string fileUrl = "file://" + outPath.generic_string();
		setOrCreateClothingDecal(part, std::string(decalPrefix) + c.suffix, c.face, TextureId(fileUrl));
	}
}

void applyTemplateClothing(Humanoid* humanoid, const TextureId& templateId, bool isShirt)
{
	if (!humanoid || templateId.isNull()) {
		return;
	}

	try {
		const std::filesystem::path cacheDir = std::filesystem::temp_directory_path() / "openrbx_clothing";
		std::filesystem::create_directories(cacheDir);
		const std::string hashPrefix = (isShirt ? "s2_" : "p2_") + hexHash(templateId.toString());
		const std::filesystem::path readyMarker = cacheDir / (hashPrefix + ".ready");

		if (std::filesystem::exists(readyMarker)) {
			if (isShirt) {
				applyCachedPartCrops(humanoid->getTorso(), kTorsoCrops, cacheDir, hashPrefix, "torso", "Shirt_");
				applyCachedPartCrops(humanoid->getRightArm(), kRightLimbCrops, cacheDir, hashPrefix, "rarm", "Shirt_");
				applyCachedPartCrops(humanoid->getLeftArm(), kLeftLimbCrops, cacheDir, hashPrefix, "larm", "Shirt_");
			}
			else {
				applyCachedPartCrops(humanoid->getTorso(), kTorsoCrops, cacheDir, hashPrefix, "torso", "Pants_");
				applyCachedPartCrops(humanoid->getRightLeg(), kRightLimbCrops, cacheDir, hashPrefix, "rleg", "Pants_");
				applyCachedPartCrops(humanoid->getLeftLeg(), kLeftLimbCrops, cacheDir, hashPrefix, "lleg", "Pants_");
			}
		}
		else {
			const std::string localFile = ContentProvider::singleton().getFile(templateId);
			if (localFile.empty()) {
				return;
			}
			G3D::GImage src(localFile, G3D::GImage::AUTODETECT);

			if (isShirt) {
				applyPartCrops(humanoid->getTorso(), src, kTorsoCrops, cacheDir, hashPrefix, "torso", "Shirt_");
				applyPartCrops(humanoid->getRightArm(), src, kRightLimbCrops, cacheDir, hashPrefix, "rarm", "Shirt_");
				applyPartCrops(humanoid->getLeftArm(), src, kLeftLimbCrops, cacheDir, hashPrefix, "larm", "Shirt_");
			}
			else {
				applyPartCrops(humanoid->getTorso(), src, kTorsoCrops, cacheDir, hashPrefix, "torso", "Pants_");
				applyPartCrops(humanoid->getRightLeg(), src, kRightLimbCrops, cacheDir, hashPrefix, "rleg", "Pants_");
				applyPartCrops(humanoid->getLeftLeg(), src, kLeftLimbCrops, cacheDir, hashPrefix, "lleg", "Pants_");
			}

			std::ofstream markerOut(readyMarker, std::ios::out | std::ios::trunc);
			if (markerOut) {
				markerOut << "1\n";
			}
		}

		// Keep T-Shirt ("roblox") decal on top of front torso clothing decal
		if (PartInstance* torso = humanoid->getTorso()) {
			if (Decal* rbx = dynamic_cast<Decal*>(torso->findFirstChildByName("roblox"))) {
				if (!rbx->getTexture().isNull()) {
					std::shared_ptr<Instance> hold = shared_from(rbx);
					hold->setParent(nullptr);
					hold->setParent(torso);
				}
			}
		}
	}
	catch (const std::exception& e) {
		StandardOut::singleton()->print(MESSAGE_WARNING, "Failed to apply clothing template: %s", e.what());
	}
	catch (...) {
	}
}

} // namespace

void tryApplyClothingStringValue(Instance* instance, const std::string& value)
{
	if (!instance || value.empty()) {
		return;
	}
	const std::string& nm = instance->getName();
	const bool isShirt = (nm == "ORBX_ShirtTemplate");
	const bool isPants = (nm == "ORBX_PantsTemplate");
	if (!isShirt && !isPants) {
		return;
	}
	if (!Network::Players::frontendProcessing(instance, false)) {
		return;
	}
	if (Humanoid* humanoid = Humanoid::modelIsCharacter(instance->getParent())) {
		applyTemplateClothing(humanoid, TextureId(value), isShirt);
	}
}

bool CharacterAppearance::askSetParent(const Instance* instance) const
{
	return dynamic_cast<const ModelInstance*>(instance) != nullptr;
}

void CharacterAppearance::onAncestorChanged(const AncestorChanged& event)
{
	if (event.child == this) {
		apply();
	}
}

void ShirtGraphic::apply(Humanoid* humanoid)
{
	if (PartInstance* torso = humanoid->getTorso()) {
		Decal* decal = dynamic_cast<Decal*>(torso->findFirstChildByName("roblox"));
		if (!decal) {
			decal = torso->findFirstChildOfType<Decal>();
		}
		if (decal) {
			decal->setTexture(graphic);
		}
	}
}

void Shirt::onAncestorChanged(const AncestorChanged& event)
{
	CharacterAppearance::onAncestorChanged(event);
	if (event.child == this && !shirtTemplate.isNull()) {
		applyTemplateToCharacter();
	}
}

void Shirt::dataChanged(const Reflection::PropertyDescriptor&)
{
	CharacterAppearance::apply();
	if (!shirtTemplate.isNull()) {
		applyTemplateToCharacter();
	}
}

void Shirt::applyTemplateToCharacter()
{
	if (!Network::Players::frontendProcessing(this, false)) {
		return;
	}
	if (Humanoid* humanoid = Humanoid::modelIsCharacter(getParent())) {
		applyTemplateClothing(humanoid, shirtTemplate, true);
	}
}

void Shirt::apply(Humanoid* humanoid)
{
	if (!shirtTemplate.isNull()) {
		if (Network::Players::frontendProcessing(this, false)) {
			applyTemplateClothing(humanoid, shirtTemplate, true);
		}
		return;
	}

	ShirtGraphic::apply(humanoid);

	if (PartInstance* torso = humanoid->getTorso()) {
		torso->setColor(torsoColor);
	}
	if (PartInstance* leftArm = humanoid->getLeftArm()) {
		leftArm->setColor(leftSleeveColor);
	}
	if (PartInstance* rightArm = humanoid->getRightArm()) {
		rightArm->setColor(rightSleeveColor);
	}
}

void Pants::onAncestorChanged(const AncestorChanged& event)
{
	CharacterAppearance::onAncestorChanged(event);
	if (event.child == this && !pantsTemplate.isNull()) {
		applyTemplateToCharacter();
	}
}

void Pants::dataChanged(const Reflection::PropertyDescriptor&)
{
	CharacterAppearance::apply();
	if (!pantsTemplate.isNull()) {
		applyTemplateToCharacter();
	}
}

void Pants::applyTemplateToCharacter()
{
	if (!Network::Players::frontendProcessing(this, false)) {
		return;
	}
	if (Humanoid* humanoid = Humanoid::modelIsCharacter(getParent())) {
		applyTemplateClothing(humanoid, pantsTemplate, false);
	}
}

void Pants::apply(Humanoid* humanoid)
{
	if (!pantsTemplate.isNull()) {
		if (Network::Players::frontendProcessing(this, false)) {
			applyTemplateClothing(humanoid, pantsTemplate, false);
		}
	}
}

void Skin::apply(Humanoid* humanoid)
{
	Shirt* shirt = getParent()->findFirstChildOfType<Shirt>();
	bool hasSolidShirt = shirt != nullptr && shirt->getShirtTemplate().isNull();

	if (PartInstance* head = humanoid->getHead()) {
		head->setColor(skinColor);
	}
	if (PartInstance* leftLeg = humanoid->getLeftLeg()) {
		leftLeg->setColor(skinColor);
	}
	if (PartInstance* rightLeg = humanoid->getRightLeg()) {
		rightLeg->setColor(skinColor);
	}
	if (!hasSolidShirt) {
		if (PartInstance* torso = humanoid->getTorso()) {
			torso->setColor(skinColor);
		}
		if (PartInstance* leftArm = humanoid->getLeftArm()) {
			leftArm->setColor(skinColor);
		}
		if (PartInstance* rightArm = humanoid->getRightArm()) {
			rightArm->setColor(skinColor);
		}
	}
}

void BodyColors::apply(Humanoid* humanoid)
{
	bool hasSkin = getParent()->findFirstChildOfType<Skin>() != nullptr;

	if (!hasSkin) {
		Shirt* shirt = getParent()->findFirstChildOfType<Shirt>();
		bool hasSolidShirt = shirt != nullptr && shirt->getShirtTemplate().isNull();

		if (PartInstance* head = humanoid->getHead()) {
			head->setColor(headColor);
		}
		if (PartInstance* leftLeg = humanoid->getLeftLeg()) {
			leftLeg->setColor(leftLegColor);
		}
		if (PartInstance* rightLeg = humanoid->getRightLeg()) {
			rightLeg->setColor(rightLegColor);
		}
		if (!hasSolidShirt) {
			if (PartInstance* torso = humanoid->getTorso()) {
				torso->setColor(torsoColor);
			}
			if (PartInstance* leftArm = humanoid->getLeftArm()) {
				leftArm->setColor(leftArmColor);
			}
			if (PartInstance* rightArm = humanoid->getRightArm()) {
				rightArm->setColor(rightArmColor);
			}
		}
	}
}

ShirtGraphic::ShirtGraphic()
{
	setName("Shirt Graphic");
}

Skin::Skin() : skinColor(BrickColor::lego_226)
{
	setName("Skin");
}

BodyColors::BodyColors()
	: headColor(BrickColor::lego_226), leftArmColor(BrickColor::lego_226), rightArmColor(BrickColor::lego_226),
	  torsoColor(BrickColor::lego_28), leftLegColor(BrickColor::lego_23), rightLegColor(BrickColor::lego_23)
{
	setName("Body Colors");
}

Shirt::Shirt()
	: leftSleeveColor(BrickColor::lego_23), rightSleeveColor(BrickColor::lego_23), torsoColor(BrickColor::lego_1)
{
	setName("Shirt");
}

Pants::Pants()
{
	setName("Pants");
}

} // namespace RBX

template class RBX::FactoryProduct<RBX::BodyColors, RBX::CharacterAppearance, RBX::sBodyColors>;
template class RBX::Reflection::Described<
	RBX::BodyColors,
	RBX::sBodyColors,
	RBX::FactoryProduct<RBX::BodyColors, RBX::CharacterAppearance, RBX::sBodyColors>>;
template class RBX::DescribedCreatable<RBX::BodyColors, RBX::CharacterAppearance, RBX::sBodyColors>;

template class RBX::FactoryProduct<RBX::ShirtGraphic, RBX::CharacterAppearance, RBX::sShirtGraphic>;
template class RBX::Reflection::Described<
	RBX::ShirtGraphic,
	RBX::sShirtGraphic,
	RBX::FactoryProduct<RBX::ShirtGraphic, RBX::CharacterAppearance, RBX::sShirtGraphic>>;
template class RBX::DescribedCreatable<RBX::ShirtGraphic, RBX::CharacterAppearance, RBX::sShirtGraphic>;

template class RBX::FactoryProduct<RBX::Skin, RBX::CharacterAppearance, RBX::sSkin>;
template class RBX::Reflection::
	Described<RBX::Skin, RBX::sSkin, RBX::FactoryProduct<RBX::Skin, RBX::CharacterAppearance, RBX::sSkin>>;
template class RBX::DescribedCreatable<RBX::Skin, RBX::CharacterAppearance, RBX::sSkin>;

template class RBX::FactoryProduct<RBX::Shirt, RBX::ShirtGraphic, RBX::sShirt>;
template class RBX::Reflection::
	Described<RBX::Shirt, RBX::sShirt, RBX::FactoryProduct<RBX::Shirt, RBX::ShirtGraphic, RBX::sShirt>>;
template class RBX::DescribedCreatable<RBX::Shirt, RBX::ShirtGraphic, RBX::sShirt>;

template class RBX::FactoryProduct<RBX::Pants, RBX::CharacterAppearance, RBX::sPants>;
template class RBX::Reflection::
	Described<RBX::Pants, RBX::sPants, RBX::FactoryProduct<RBX::Pants, RBX::CharacterAppearance, RBX::sPants>>;
template class RBX::DescribedCreatable<RBX::Pants, RBX::CharacterAppearance, RBX::sPants>;
