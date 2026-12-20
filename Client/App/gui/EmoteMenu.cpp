#include "gui/EmoteMenu.h"

#include "network/Player.h"
#include "network/Players.h"
#include "v8datamodel/Value.h"

#include <algorithm>
#include <sstream>

namespace RBX {

namespace {
constexpr float kDefaultX = 300.0f;
constexpr float kDefaultY = 20.0f;
constexpr float kPanelW = 200.0f;
constexpr float kRowH = 22.0f;
constexpr float kHeaderH = 20.0f;

class ToggleEmotesVerb : public Verb
{
private:
	EmoteMenu* owner;

public:
	ToggleEmotesVerb(VerbContainer* container, EmoteMenu* owner)
		: Verb(container, "ToggleEmotes"), owner(owner)
	{
	}

	bool isChecked() const override { return owner && owner->isMenuOpen(); }

	void doIt(IDataState*) override
	{
		if (owner) {
			owner->toggleMenu();
		}
	}
};
} // namespace

EmoteMenu::EmoteMenu(VerbContainer* verbContainer) : menuOpen(false), hoverIndex(-1)
{
	setName("VentusEmoteMenu");
	setGuiSize(G3D::Vector2(0, 0));
	if (verbContainer) {
		toggleVerb = std::make_unique<ToggleEmotesVerb>(verbContainer, this);
	}
}

void EmoteMenu::toggleMenu()
{
	menuOpen = !menuOpen;
	hoverIndex = -1;
	if (menuOpen) {
		refreshEntries();
	}
}

void EmoteMenu::refreshEntries()
{
	std::string raw;
	if (Network::Player* localPlayer = Network::Players::findLocalPlayer(this)) {
		if (Instance* inst = localPlayer->findFirstChildByName("VentusEmotes")) {
			if (auto* sv = dynamic_cast<Value<std::string, sStringValue>*>(inst)) {
				raw = sv->getValue();
			}
		}
	}
	if (raw == lastRawValue) {
		return;
	}
	lastRawValue = raw;
	cachedEntries.clear();

	std::istringstream ss(raw);
	std::string item;
	while (std::getline(ss, item, ';')) {
		if (item.empty()) {
			continue;
		}
		size_t p1 = item.find('|');
		if (p1 == std::string::npos) {
			continue;
		}
		size_t p2 = item.find('|', p1 + 1);
		if (p2 == std::string::npos) {
			continue;
		}
		int slot = 0;
		try {
			slot = std::stoi(item.substr(0, p1));
		}
		catch (...) {
			continue;
		}
		std::string cmd = item.substr(p1 + 1, p2 - p1 - 1);
		std::string name = item.substr(p2 + 1);
		if (slot >= 1 && slot <= 8 && !cmd.empty()) {
			cachedEntries.push_back({slot, cmd, name.empty() ? cmd : name});
		}
	}
	std::sort(cachedEntries.begin(), cachedEntries.end(), [](const EmoteSlotEntry& a, const EmoteSlotEntry& b) {
		return a.slot < b.slot;
	});
}

void EmoteMenu::triggerCommand(const std::string& command)
{
	if (command.empty()) {
		return;
	}
	if (Network::Players* players = ServiceProvider::find<Network::Players>(this)) {
		players->chat("/e " + command);
	}
	closeMenu();
}

bool EmoteMenu::onNumberKey(int keyNum)
{
	if (!menuOpen || keyNum < 1 || keyNum > 8) {
		return false;
	}
	refreshEntries();
	for (const EmoteSlotEntry& entry : cachedEntries) {
		if (entry.slot == keyNum) {
			triggerCommand(entry.command);
			return true;
		}
	}
	return true;
}

G3D::Rect2D EmoteMenu::panelRect() const
{
	float x = kDefaultX;
	float y = kDefaultY;
	if (const Instance* root = getParent()) {
		if (const auto* mainMenu = dynamic_cast<const GuiItem*>(root->findFirstChildByName("MainMenu"))) {
			float curX = 0.0f;
			for (unsigned int i = 0; i < mainMenu->numChildren(); ++i) {
				const auto* child = dynamic_cast<const GuiItem*>(mainMenu->getChild(i));
				if (!child) {
					continue;
				}
				const G3D::Vector2 sz = child->getSize();
				if (child->getName() == "Emotes") {
					x = curX;
					y = sz.y;
					break;
				}
				curX += sz.x;
			}
		}
	}
	const int rows = cachedEntries.empty() ? 1 : static_cast<int>(cachedEntries.size());
	const float h = kHeaderH + rows * kRowH;
	return G3D::Rect2D::xyxy(x, y, x + kPanelW, y + h);
}

void EmoteMenu::render2d(Adorn* adorn)
{
	if (!menuOpen) {
		return;
	}
	refreshEntries();

	// Authentic 2007 dropdown menu style (matches SafeChat: white fill, 1px black border, light gray header/hover, black text)
	const G3D::Rect2D pr = panelRect();
	adorn->rect2d(pr, G3D::Color4(1.0f, 1.0f, 1.0f, 1.0f));
	adorn->rect2d(
		G3D::Rect2D::xyxy(pr.x0(), pr.y0(), pr.x1(), pr.y0() + kHeaderH),
		G3D::Color4(0.88f, 0.88f, 0.88f, 1.0f)
	);
	adorn->line2d(
		G3D::Vector2(pr.x0(), pr.y0() + kHeaderH),
		G3D::Vector2(pr.x1(), pr.y0() + kHeaderH),
		G3D::Color4(0.0f, 0.0f, 0.0f, 1.0f)
	);
	adorn->drawFont2D(
		"Emotes (1-8 / B)",
		G3D::Vector2(pr.x0() + 8.0f, pr.y0() + 4.0f),
		11,
		G3D::Color4(G3D::Color3::black()),
		G3D::Color4::clear(),
		Adorn::XALIGN_LEFT,
		Adorn::YALIGN_TOP,
		Adorn::PROPORTIONAL_SPACING
	);

	float y = pr.y0() + kHeaderH;
	if (cachedEntries.empty()) {
		adorn->drawFont2D(
			"No emotes equipped.",
			G3D::Vector2(pr.x0() + 8.0f, y + 5.0f),
			11,
			G3D::Color4(0.35f, 0.35f, 0.35f, 1.0f),
			G3D::Color4::clear(),
			Adorn::XALIGN_LEFT,
			Adorn::YALIGN_TOP,
			Adorn::PROPORTIONAL_SPACING
		);
	}
	else {
		for (size_t i = 0; i < cachedEntries.size(); ++i) {
			const EmoteSlotEntry& entry = cachedEntries[i];
			if (static_cast<int>(i) == hoverIndex) {
				adorn->rect2d(
					G3D::Rect2D::xyxy(pr.x0(), y, pr.x1(), y + kRowH),
					G3D::Color4(0.75f, 0.75f, 0.75f, 1.0f)
				);
			}
			std::ostringstream left;
			left << entry.slot << ". " << entry.name;
			adorn->drawFont2D(
				left.str(),
				G3D::Vector2(pr.x0() + 8.0f, y + 4.0f),
				12,
				G3D::Color4(G3D::Color3::black()),
				G3D::Color4::clear(),
				Adorn::XALIGN_LEFT,
				Adorn::YALIGN_TOP,
				Adorn::PROPORTIONAL_SPACING
			);
			std::ostringstream right;
			right << "/e " << entry.command;
			adorn->drawFont2D(
				right.str(),
				G3D::Vector2(pr.x1() - 8.0f, y + 5.0f),
				11,
				G3D::Color4(0.35f, 0.35f, 0.35f, 1.0f),
				G3D::Color4::clear(),
				Adorn::XALIGN_RIGHT,
				Adorn::YALIGN_TOP,
				Adorn::PROPORTIONAL_SPACING
			);
			if (i + 1 < cachedEntries.size()) {
				adorn->line2d(
					G3D::Vector2(pr.x0(), y + kRowH),
					G3D::Vector2(pr.x1(), y + kRowH),
					G3D::Color4(0.80f, 0.80f, 0.80f, 1.0f)
				);
			}
			y += kRowH;
		}
	}

	adorn->outlineRect2d(pr, 1.0f, G3D::Color4(0.0f, 0.0f, 0.0f, 1.0f));
}

GuiResponse EmoteMenu::process(const GuiEvent& event)
{
	if (!menuOpen) {
		return GuiResponse::notUsed();
	}
	const G3D::Vector2 mp = event.mousePosition;
	const G3D::Rect2D pr = panelRect();

	if (event.eventType == UIEvent::MOUSE_MOVE) {
		if (pr.contains(mp) && mp.y >= pr.y0() + kHeaderH && !cachedEntries.empty()) {
			int idx = static_cast<int>((mp.y - (pr.y0() + kHeaderH)) / kRowH);
			hoverIndex = (idx >= 0 && idx < static_cast<int>(cachedEntries.size())) ? idx : -1;
		}
		else {
			hoverIndex = -1;
		}
		return GuiResponse::notUsed();
	}

	if (event.eventType == UIEvent::MOUSE_LEFT_BUTTON_DOWN) {
		if (pr.contains(mp)) {
			if (mp.y >= pr.y0() + kHeaderH && !cachedEntries.empty()) {
				int idx = static_cast<int>((mp.y - (pr.y0() + kHeaderH)) / kRowH);
				if (idx >= 0 && idx < static_cast<int>(cachedEntries.size())) {
					triggerCommand(cachedEntries[idx].command);
				}
			}
			return GuiResponse::used();
		}
		// Clicking outside the dropdown closes it (unless clicking the Emotes ribbon item itself, which toggles it)
		bool onEmotesBtn = false;
		if (const Instance* root = getParent()) {
			if (const auto* mainMenu = dynamic_cast<const GuiItem*>(root->findFirstChildByName("MainMenu"))) {
				float curX = 0.0f;
				for (unsigned int i = 0; i < mainMenu->numChildren(); ++i) {
					const auto* child = dynamic_cast<const GuiItem*>(mainMenu->getChild(i));
					if (!child) {
						continue;
					}
					const G3D::Vector2 sz = child->getSize();
					if (child->getName() == "Emotes") {
						onEmotesBtn = G3D::Rect2D::xyxy(curX, 0.0f, curX + sz.x, sz.y).contains(mp);
						break;
					}
					curX += sz.x;
				}
			}
		}
		if (!onEmotesBtn) {
			closeMenu();
		}
	}
	return GuiResponse::notUsed();
}

} // namespace RBX
