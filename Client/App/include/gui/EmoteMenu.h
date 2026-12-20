#ifndef GUI_EMOTEMENU_H
#define GUI_EMOTEMENU_H

#include "gui/GUI.h"

#include <string>
#include <vector>

namespace RBX {

struct EmoteSlotEntry
{
	int slot;
	std::string command;
	std::string name;
};

class EmoteMenu : public GuiItem
{
private:
	bool menuOpen;
	std::vector<EmoteSlotEntry> cachedEntries;
	std::string lastRawValue;

	void refreshEntries();
	void triggerCommand(const std::string& command);
	G3D::Rect2D buttonRect() const;
	G3D::Rect2D panelRect() const;

	void render2d(Adorn* adorn) override;
	GuiResponse process(const GuiEvent& event) override;

public:
	EmoteMenu();
	~EmoteMenu() override = default;

	bool isMenuOpen() const { return menuOpen; }
	void toggleMenu();
	void closeMenu() { menuOpen = false; }
	bool onNumberKey(int keyNum);
};

} // namespace RBX

#endif // GUI_EMOTEMENU_H
