#include "gui/EmoteMenu.h"

#include "network/Player.h"
#include "network/Players.h"
#include "v8datamodel/Value.h"

#include <algorithm>
#include <sstream>

namespace RBX {

namespace {
constexpr float kBtnX = 6.0f;
constexpr float kBtnY = 26.0f;
constexpr float kBtnW = 86.0f;
constexpr float kBtnH = 20.0f;
constexpr float kPanelW = 220.0f;
constexpr float kRowH = 20.0f;
constexpr float kPadY = 6.0f;
} // namespace

EmoteMenu::EmoteMenu() : menuOpen(false)
{
	setName("VentusEmoteMenu");
	setGuiSize(G3D::Vector2(kBtnW, kBtnH));
}

void EmoteMenu::toggleMenu()
{
	menuOpen = !menuOpen;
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
	menuOpen = false;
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

G3D::Rect2D EmoteMenu::buttonRect() const
{
	return G3D::Rect2D::xyxy(kBtnX, kBtnY, kBtnX + kBtnW, kBtnY + kBtnH);
}

G3D::Rect2D EmoteMenu::panelRect() const
{
	const int rows = cachedEntries.empty() ? 1 : static_cast<int>(cachedEntries.size());
	const float h = kPadY * 2.0f + rows * kRowH + 18.0f;
	return G3D::Rect2D::xyxy(kBtnX, kBtnY + kBtnH + 3.0f, kBtnX + kPanelW, kBtnY + kBtnH + 3.0f + h);
}

void EmoteMenu::render2d(Adorn* adorn)
{
	refreshEntries();

	// Classic 2007 toggle button (neutral translucent gray like MainMenu, white/black when open)
	const G3D::Rect2D br = buttonRect();
	const G3D::Color4 btnBg = menuOpen ? G3D::Color4(0.72f, 0.72f, 0.72f, 1.0f) : translucentBackdrop();
	const G3D::Color4 btnBorder = menuOpen ? G3D::Color4(0.0f, 0.0f, 0.0f, 1.0f) : G3D::Color4(0.0f, 0.0f, 0.0f, 0.45f);
	const G3D::Color4 btnText = menuOpen ? G3D::Color4(G3D::Color3::black()) : G3D::Color4(G3D::Color3::white());
	adorn->rect2d(br, btnBg);
	adorn->outlineRect2d(br, 1.0f, btnBorder);
	adorn->drawFont2D(
		"Emotes (B)",
		G3D::Vector2(br.x0() + 8.0f, br.y0() + 3.0f),
		12,
		btnText,
		G3D::Color4::clear(),
		Adorn::XALIGN_LEFT,
		Adorn::YALIGN_TOP,
		Adorn::PROPORTIONAL_SPACING
	);

	if (!menuOpen) {
		return;
	}

	// Classic 2007 popup menu (matches SafeChat: white fill, 1px black border, gray header, black text)
	const G3D::Rect2D pr = panelRect();
	adorn->rect2d(pr, G3D::Color4(1.0f, 1.0f, 1.0f, 1.0f));
	adorn->rect2d(
		G3D::Rect2D::xyxy(pr.x0(), pr.y0(), pr.x1(), pr.y0() + 20.0f),
		G3D::Color4(0.85f, 0.85f, 0.85f, 1.0f)
	);
	adorn->outlineRect2d(pr, 1.0f, G3D::Color4(0.0f, 0.0f, 0.0f, 1.0f));
	adorn->drawFont2D(
		"Emotes (1-8 / /e)",
		G3D::Vector2(pr.x0() + 8.0f, pr.y0() + 4.0f),
		11,
		G3D::Color4(G3D::Color3::black()),
		G3D::Color4::clear(),
		Adorn::XALIGN_LEFT,
		Adorn::YALIGN_TOP,
		Adorn::PROPORTIONAL_SPACING
	);

	float y = pr.y0() + 22.0f;
	if (cachedEntries.empty()) {
		adorn->drawFont2D(
			"No emotes equipped.",
			G3D::Vector2(pr.x0() + 8.0f, y),
			11,
			G3D::Color4(0.35f, 0.35f, 0.35f, 1.0f),
			G3D::Color4::clear(),
			Adorn::XALIGN_LEFT,
			Adorn::YALIGN_TOP,
			Adorn::PROPORTIONAL_SPACING
		);
		return;
	}

	for (const EmoteSlotEntry& entry : cachedEntries) {
		std::ostringstream line;
		line << "[" << entry.slot << "] " << entry.name << " (/e " << entry.command << ")";
		adorn->drawFont2D(
			line.str(),
			G3D::Vector2(pr.x0() + 8.0f, y + 2.0f),
			11,
			G3D::Color4(G3D::Color3::black()),
			G3D::Color4::clear(),
			Adorn::XALIGN_LEFT,
			Adorn::YALIGN_TOP,
			Adorn::PROPORTIONAL_SPACING
		);
		y += kRowH;
	}
}

GuiResponse EmoteMenu::process(const GuiEvent& event)
{
	if (event.eventType == UIEvent::MOUSE_LEFT_BUTTON_DOWN) {
		const G3D::Vector2 mp = event.mousePosition;
		if (buttonRect().contains(mp)) {
			toggleMenu();
			return GuiResponse::used();
		}
		if (menuOpen) {
			const G3D::Rect2D pr = panelRect();
			if (pr.contains(mp)) {
				float y = pr.y0() + 22.0f;
				for (const EmoteSlotEntry& entry : cachedEntries) {
					if (mp.y >= y && mp.y < y + kRowH) {
						triggerCommand(entry.command);
						return GuiResponse::used();
					}
					y += kRowH;
				}
				return GuiResponse::used();
			}
			menuOpen = false;
		}
	}
	return GuiResponse::notUsed();
}

} // namespace RBX
