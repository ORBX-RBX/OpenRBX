#ifndef V8DATAMODEL_CHARACTERAPPEARANCE_H
#define V8DATAMODEL_CHARACTERAPPEARANCE_H

#include "humanoid/Humanoid.h"
#include "network/Players.h"
#include "reflection/property.h"
#include "util/TextureId.h"
#include "v8datamodel/BrickColor.h"
#include "v8tree/Instance.h"

namespace RBX {

extern const char sSkin[];

extern const char sBodyColors[];

extern const char sShirt[];

extern const char sPants[];

extern const char sShirtGraphic[];

class CharacterAppearance : public Instance
{
private:
	virtual void apply(Humanoid* humanoid) = 0;

public:
	void apply()
	{
		if (Network::Players::backendProcessing(this, false)) {
			if (Humanoid* humanoid = Humanoid::modelIsCharacter(getParent())) {
				apply(humanoid);
			}
		}
	}

protected:
	void onAncestorChanged(const AncestorChanged& event) override;
	bool askSetParent(const Instance* instance) const override;
};

class ShirtGraphic : public DescribedCreatable<ShirtGraphic, CharacterAppearance, sShirtGraphic>
{
private:
	TextureId graphic;

public:
	static Reflection::BoundProp<TextureId, 1> prop_Graphic;

	ShirtGraphic();

protected:
	void apply(Humanoid* humanoid) override;

private:
	void dataChanged(const Reflection::PropertyDescriptor&) { CharacterAppearance::apply(); }
};

class Shirt : public DescribedCreatable<Shirt, ShirtGraphic, sShirt>
{
private:
	BrickColor leftSleeveColor;
	BrickColor rightSleeveColor;
	BrickColor torsoColor;
	TextureId shirtTemplate;

public:
	static Reflection::BoundProp<BrickColor, 1> prop_leftSleeveColor;
	static Reflection::BoundProp<BrickColor, 1> prop_rightSleeveColor;
	static Reflection::BoundProp<BrickColor, 1> prop_torsoColor;
	static Reflection::BoundProp<TextureId, 1> prop_ShirtTemplate;

	Shirt();

	const TextureId& getShirtTemplate() const { return shirtTemplate; }

protected:
	void onAncestorChanged(const AncestorChanged& event) override;

private:
	void apply(Humanoid* humanoid) override;
	void applyTemplateToCharacter();

	void dataChanged(const Reflection::PropertyDescriptor&);
};

class Pants : public DescribedCreatable<Pants, CharacterAppearance, sPants>
{
private:
	TextureId pantsTemplate;

public:
	static Reflection::BoundProp<TextureId, 1> prop_PantsTemplate;

	Pants();

	const TextureId& getPantsTemplate() const { return pantsTemplate; }

protected:
	void onAncestorChanged(const AncestorChanged& event) override;

private:
	void apply(Humanoid* humanoid) override;
	void applyTemplateToCharacter();

	void dataChanged(const Reflection::PropertyDescriptor&);
};

class Skin : public DescribedCreatable<Skin, CharacterAppearance, sSkin>
{
private:
	BrickColor skinColor;

public:
	static Reflection::BoundProp<BrickColor, 1> prop_skinColor;

	Skin();

private:
	void apply(Humanoid* humanoid) override;

	void dataChanged(const Reflection::PropertyDescriptor&) { CharacterAppearance::apply(); }
};

class BodyColors : public DescribedCreatable<BodyColors, CharacterAppearance, sBodyColors>
{
private:
	BrickColor headColor;
	BrickColor leftArmColor;
	BrickColor rightArmColor;
	BrickColor torsoColor;
	BrickColor leftLegColor;
	BrickColor rightLegColor;

public:
	static Reflection::BoundProp<BrickColor, 1> prop_HeadColor;
	static Reflection::BoundProp<BrickColor, 1> prop_LeftArmColor;
	static Reflection::BoundProp<BrickColor, 1> prop_RightArmColor;
	static Reflection::BoundProp<BrickColor, 1> prop_TorsoColor;
	static Reflection::BoundProp<BrickColor, 1> prop_LeftLegColor;
	static Reflection::BoundProp<BrickColor, 1> prop_RightLegColor;

	BodyColors();

private:
	void apply(Humanoid* humanoid) override;

	void dataChanged(const Reflection::PropertyDescriptor&) { CharacterAppearance::apply(); }
};

void tryApplyClothingStringValue(Instance* instance, const std::string& value);

} // namespace RBX

#endif // V8DATAMODEL_CHARACTERAPPEARANCE_H
