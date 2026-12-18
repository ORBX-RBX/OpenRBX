#ifndef GUI_HEALTHHUD_H
#define GUI_HEALTHHUD_H

#include "gui/GUI.h"

#include <memory>

namespace RBX {

class HealthHud : public GuiItem
{
private:
	void render2d(Adorn* adorn) override;

public:
	HealthHud();
};

} // namespace RBX

#endif // GUI_HEALTHHUD_H
