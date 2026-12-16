#ifndef CHATPROMPT_H
#define CHATPROMPT_H

#include "RobloxWnd.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>

class ChatEnter;
class CRobloxApp;

namespace RBX {
class DataModel;

namespace Network {
class Players;
}
} // namespace RBX

class CChatPrompt
{
public:
	CChatPrompt(CRobloxApp& app, CRobloxWnd& viewport);
	~CChatPrompt();

	void setDataModel(RBX::DataModel* dataModel);
	void activate();
	void focusViewport();
	bool hasFocus() const { return m_focused; }
	bool preTranslateEvent(const RBX::Platform::Event& event);

	void render(RBX::Adorn* adorn);

private:
	void clearPromptText();
	void setWindowText(const std::string& text);
	void OnKeyDown(uint32_t scancode);
	void OnChar(const char* text);
	void OnTextEditing(const char* text, int32_t start, int32_t length);

	CRobloxApp& m_app;
	CRobloxWnd& m_viewport;
	std::shared_ptr<bool> m_alive;
	std::shared_ptr<ChatEnter> m_chatEnter;
	std::shared_ptr<RBX::DataModel> m_dataModel;
	RBX::Network::Players* m_players;
	std::string m_text;
	std::string m_composition;
	std::size_t m_cursor;
	bool m_focused;
	unsigned m_pressedButtons;
};

#endif // CHATPROMPT_H
