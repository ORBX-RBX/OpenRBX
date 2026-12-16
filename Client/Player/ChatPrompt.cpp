#include "ChatPrompt.h"

#include "ChatEnter.h"
#include "Roblox.h"
#include "network/Players.h"
#include "util/object.h"
#include "v8datamodel/DataModel.h"

#include <SDL3/SDL_scancode.h>
#include <algorithm>
#include <exception>

static const char* const chatPromptText = "To chat click here or press the \"/\" key";
static const double fontSize = 12.0;
static const float textMargin = 2.0f;

static bool isContinuationByte(char byte)
{
	return (static_cast<unsigned char>(byte) & 0xC0) == 0x80;
}

CChatPrompt::CChatPrompt(CRobloxApp& app, CRobloxWnd& viewport)
	: m_app(app), m_viewport(viewport), m_alive(std::make_shared<bool>(true)), m_players(nullptr),
	  m_text(chatPromptText), m_cursor(m_text.size()), m_focused(false), m_pressedButtons(0)
{
}

CChatPrompt::~CChatPrompt()
{
	if (m_focused) {
		focusViewport();
	}
	m_viewport.window()->setTextCursor(false);
	setDataModel(nullptr);
}

void CChatPrompt::setWindowText(const std::string& text)
{
	m_text = text;
	m_composition.clear();
	m_cursor = m_text.size();
	m_viewport.InvalidateRunView();
}

void CChatPrompt::clearPromptText()
{
	if (m_text == chatPromptText) {
		setWindowText("");
	}
}

void CChatPrompt::activate()
{
	if (m_focused || !m_players) {
		return;
	}

	m_focused = true;
	m_viewport.OnKillFocus();
	m_viewport.window()->setTextInput(true);
	clearPromptText();
	m_viewport.InvalidateRunView();
}

void CChatPrompt::focusViewport()
{
	if (!m_focused) {
		return;
	}

	m_focused = false;
	m_composition.clear();
	m_viewport.window()->setTextInput(false);
	m_viewport.OnSetFocus();
	m_viewport.InvalidateRunView();
}

void CChatPrompt::OnKeyDown(uint32_t scancode)
{
	switch (scancode) {
	case SDL_SCANCODE_RETURN:
	case SDL_SCANCODE_KP_ENTER:
		if (!m_composition.empty()) {
			m_text.insert(m_cursor, m_composition);
			m_cursor += m_composition.size();
			m_composition.clear();
		}
		if (m_players && !m_text.empty()) {
			try {
				{
					RBX::DataModel::Lock lock(m_dataModel);
					m_players->chat(m_text);
				}
				setWindowText(chatPromptText);
			}
			catch (std::exception&) {
			}
		}
		focusViewport();
		break;
	case SDL_SCANCODE_ESCAPE:
		setWindowText(chatPromptText);
		focusViewport();
		break;
	case SDL_SCANCODE_BACKSPACE:
		if (!m_composition.empty()) {
			return;
		}
		if (m_cursor > 0) {
			std::size_t start = m_cursor - 1;
			while (start > 0 && isContinuationByte(m_text[start])) {
				start--;
			}
			m_text.erase(start, m_cursor - start);
			m_cursor = start;
		}
		break;
	case SDL_SCANCODE_DELETE:
		if (!m_composition.empty()) {
			return;
		}
		if (m_cursor < m_text.size()) {
			std::size_t end = m_cursor + 1;
			while (end < m_text.size() && isContinuationByte(m_text[end])) {
				end++;
			}
			m_text.erase(m_cursor, end - m_cursor);
		}
		break;
	case SDL_SCANCODE_LEFT:
		if (!m_composition.empty()) {
			return;
		}
		if (m_cursor > 0) {
			m_cursor--;
			while (m_cursor > 0 && isContinuationByte(m_text[m_cursor])) {
				m_cursor--;
			}
		}
		break;
	case SDL_SCANCODE_RIGHT:
		if (!m_composition.empty()) {
			return;
		}
		if (m_cursor < m_text.size()) {
			m_cursor++;
			while (m_cursor < m_text.size() && isContinuationByte(m_text[m_cursor])) {
				m_cursor++;
			}
		}
		break;
	case SDL_SCANCODE_HOME:
		if (!m_composition.empty()) {
			return;
		}
		m_cursor = 0;
		break;
	case SDL_SCANCODE_END:
		if (!m_composition.empty()) {
			return;
		}
		m_cursor = m_text.size();
		break;
	default:
		return;
	}
	m_viewport.InvalidateRunView();
}

void CChatPrompt::OnChar(const char* text)
{
	m_composition.clear();
	if (!text) {
		m_viewport.InvalidateRunView();
		return;
	}

	std::string inserted(text);
	m_text.insert(m_cursor, inserted);
	m_cursor += inserted.size();
	m_viewport.InvalidateRunView();
}

void CChatPrompt::OnTextEditing(const char* text, int32_t /*start*/, int32_t /*length*/)
{
	m_composition = text ? text : "";
	m_viewport.InvalidateRunView();
}

bool CChatPrompt::preTranslateEvent(const RBX::Platform::Event& event)
{
	using Type = RBX::Platform::Event::Type;

	const unsigned button = 1u << static_cast<unsigned>(event.button);

	switch (event.type) {
	case Type::ButtonDown:
		if (event.y < m_viewport.viewHeight() || event.x >= m_viewport.viewWidth()) {
			return false;
		}
		m_pressedButtons |= button;
		activate();
		return true;
	case Type::ButtonUp:
		if (m_pressedButtons & button) {
			m_pressedButtons &= ~button;
			return true;
		}
		return false;
	case Type::Motion:
		m_viewport.window()->setTextCursor(event.y >= m_viewport.viewHeight() && event.x < m_viewport.viewWidth());
		return false;
	case Type::KeyDown:
		if (!m_focused) {
			return false;
		}
		OnKeyDown(event.scancode);
		return true;
	case Type::KeyUp:
		return m_focused;
	case Type::TextInput:
		if (!m_focused) {
			return false;
		}
		OnChar(event.text);
		return true;
	case Type::TextEditing:
		if (!m_focused) {
			return false;
		}
		OnTextEditing(event.text, event.editStart, event.editLength);
		return true;
	default:
		return false;
	}
}

void CChatPrompt::render(RBX::Adorn* adorn)
{
	const float density = m_viewport.window()->pixelDensity();
	const double size = fontSize * density;
	const float margin = textMargin * density;
	const G3D::Rect2D viewport = adorn->getViewport();

	G3D::Color4 textColor;
	if (m_focused) {
		adorn->rect2d(viewport, G3D::Color4(G3D::Color3::fromARGB(0xE6E6FA)));
		textColor = G3D::Color4(G3D::Color3::black());
	}
	else {
		adorn->rect2d(viewport, G3D::Color4(G3D::Color3::fromARGB(0x404040)));
		textColor = G3D::Color4(G3D::Color3::fromARGB(0xFFFFC8));
	}

	std::string displayText = m_text;
	if (!m_composition.empty()) {
		displayText.insert(m_cursor, m_composition);
	}

	const float beforeComp =
		adorn->get2DStringBounds(m_text.substr(0, m_cursor), size, RBX::Adorn::PROPORTIONAL_SPACING).x;
	const float caret =
		adorn->get2DStringBounds(displayText.substr(0, m_cursor + m_composition.size()), size, RBX::Adorn::PROPORTIONAL_SPACING).x;
	const float scroll = std::max(0.0f, caret + 2.0f * margin - viewport.width());
	const float x = margin - scroll;
	const float y = viewport.height() / 2.0f;

	adorn->drawFont2D(
		displayText,
		G3D::Vector2(x, y),
		size,
		textColor,
		G3D::Color4::clear(),
		RBX::Adorn::XALIGN_LEFT,
		RBX::Adorn::YALIGN_CENTER,
		RBX::Adorn::PROPORTIONAL_SPACING
	);

	if (m_focused) {
		const float half = static_cast<float>(size) / 2.0f;
		if (!m_composition.empty() && caret > beforeComp) {
			adorn->line2d(G3D::Vector2(x + beforeComp, y + half), G3D::Vector2(x + caret, y + half), textColor);
		}
		adorn->line2d(G3D::Vector2(x + caret, y - half), G3D::Vector2(x + caret, y + half), textColor);
	}
}

void CChatPrompt::setDataModel(RBX::DataModel* dataModel)
{
	m_dataModel = RBX::shared_from(dataModel);
	RBX::DataModel::Lock lock(m_dataModel);

	if (m_chatEnter) {
		m_chatEnter->activate = nullptr;
		m_chatEnter->setParent(nullptr);
		m_chatEnter.reset();
	}

	m_players = dataModel ? dataModel->create<RBX::Network::Players>() : nullptr;
	if (dataModel) {
		m_chatEnter = RBX::Creatable<RBX::Instance>::create<ChatEnter>();
		m_chatEnter->activate = [this]() { m_app.post(m_alive, [this]() { activate(); }); };
		m_chatEnter->setParent(dataModel->getGuiHooks());
	}
}
