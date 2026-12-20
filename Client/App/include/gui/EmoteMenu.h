#ifndef GUI_EMOTEMENU_H
#define GUI_EMOTEMENU_H

#include "gui/GUI.h"
#include "v8tree/Verb.h"

#include <memory>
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
	int hoverIndex;
	std::vector<EmoteSlotEntry> cachedEntries;
	std::string lastRawValue;
	std::unique_ptr<Verb> toggleVerb;

	void refreshEntries();
	void triggerCommand(const std::string& command);
	G3D::Rect2D panelRect() const;

	void render2d(Adorn* adorn) override;
	GuiResponse process(const GuiEvent& event) override;

public:
	explicit EmoteMenu(VerbContainer* verbContainer = nullptr);
	~EmoteMenu() override = default;

	bool isMenuOpen() const { return menuOpen; }
	void toggleMenu();
	void closeMenu()
	{
		menuOpen = false;
		hoverIndex = -1;
	}
	bool onNumberKey(int keyNum);
};

} // namespace RBX

#endif // GUI_EMOTEMENU_H
