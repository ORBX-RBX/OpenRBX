#ifndef CHATENTER_H
#define CHATENTER_H

#include "gui/GUI.h"

#include <functional>

class ChatEnter : public RBX::GuiItem
{
public:
	ChatEnter();

	RBX::GuiResponse process(const RBX::GuiEvent& event) override;

	std::function<void()> activate;
};

#endif // CHATENTER_H
