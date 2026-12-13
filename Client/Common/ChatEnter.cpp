#include "ChatEnter.h"

ChatEnter::ChatEnter()
{
}

RBX::GuiResponse ChatEnter::process(const RBX::GuiEvent& event)
{
	if (event.isKeyPressedEvent(SDLK_SLASH)) {
		if (activate) {
			activate();
		}
		return RBX::GuiResponse::used();
	}

	return RBX::GuiResponse::notUsed();
}
