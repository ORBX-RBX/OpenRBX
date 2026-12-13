#include "UserInput.h"

#include "ActiveDocView.h"
#include "CommandIds.h"
#include "MainFrm.h"
#include "Resources.h"
#include "Roblox.h"
#include "UserInputUtil.h"
#include "rbxgraphics/Adorn.h"
#include "rbxgraphics/TextureProxyBase.h"
#include "renderlib/G3DTexture.h"
#include "util/ContentProvider.h"
#include "util/FrameInterpolator.h"
#include "v8datamodel/DataModel.h"
#include "v8datamodel/Workspace.h"

#include <G3D/GImage.h>
#include <OgreImage.h>
#include <SDL3/SDL_scancode.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <span>
#include <vector>

struct ScanCodeEntry
{
	SDL_Scancode sdlScancode;
	KeyboardScanCode scanCode;
};

static const ScanCodeEntry scanCodes[] = {
	{SDL_SCANCODE_ESCAPE, SCAN_ESCAPE},
	{SDL_SCANCODE_1, SCAN_1},
	{SDL_SCANCODE_2, SCAN_2},
	{SDL_SCANCODE_3, SCAN_3},
	{SDL_SCANCODE_4, SCAN_4},
	{SDL_SCANCODE_5, SCAN_5},
	{SDL_SCANCODE_6, SCAN_6},
	{SDL_SCANCODE_7, SCAN_7},
	{SDL_SCANCODE_8, SCAN_8},
	{SDL_SCANCODE_9, SCAN_9},
	{SDL_SCANCODE_0, SCAN_0},
	{SDL_SCANCODE_MINUS, SCAN_MINUS},
	{SDL_SCANCODE_EQUALS, SCAN_EQUALS},
	{SDL_SCANCODE_BACKSPACE, SCAN_BACK},
	{SDL_SCANCODE_TAB, SCAN_TAB},
	{SDL_SCANCODE_Q, SCAN_Q},
	{SDL_SCANCODE_W, SCAN_W},
	{SDL_SCANCODE_E, SCAN_E},
	{SDL_SCANCODE_R, SCAN_R},
	{SDL_SCANCODE_T, SCAN_T},
	{SDL_SCANCODE_Y, SCAN_Y},
	{SDL_SCANCODE_U, SCAN_U},
	{SDL_SCANCODE_I, SCAN_I},
	{SDL_SCANCODE_O, SCAN_O},
	{SDL_SCANCODE_P, SCAN_P},
	{SDL_SCANCODE_LEFTBRACKET, SCAN_LBRACKET},
	{SDL_SCANCODE_RIGHTBRACKET, SCAN_RBRACKET},
	{SDL_SCANCODE_RETURN, SCAN_RETURN},
	{SDL_SCANCODE_LCTRL, SCAN_LCONTROL},
	{SDL_SCANCODE_A, SCAN_A},
	{SDL_SCANCODE_S, SCAN_S},
	{SDL_SCANCODE_D, SCAN_D},
	{SDL_SCANCODE_F, SCAN_F},
	{SDL_SCANCODE_G, SCAN_G},
	{SDL_SCANCODE_H, SCAN_H},
	{SDL_SCANCODE_J, SCAN_J},
	{SDL_SCANCODE_K, SCAN_K},
	{SDL_SCANCODE_L, SCAN_L},
	{SDL_SCANCODE_SEMICOLON, SCAN_SEMICOLON},
	{SDL_SCANCODE_APOSTROPHE, SCAN_APOSTROPHE},
	{SDL_SCANCODE_GRAVE, SCAN_GRAVE},
	{SDL_SCANCODE_LSHIFT, SCAN_LSHIFT},
	{SDL_SCANCODE_BACKSLASH, SCAN_BACKSLASH},
	{SDL_SCANCODE_Z, SCAN_Z},
	{SDL_SCANCODE_X, SCAN_X},
	{SDL_SCANCODE_C, SCAN_C},
	{SDL_SCANCODE_V, SCAN_V},
	{SDL_SCANCODE_B, SCAN_B},
	{SDL_SCANCODE_N, SCAN_N},
	{SDL_SCANCODE_M, SCAN_M},
	{SDL_SCANCODE_COMMA, SCAN_COMMA},
	{SDL_SCANCODE_PERIOD, SCAN_PERIOD},
	{SDL_SCANCODE_SLASH, SCAN_SLASH},
	{SDL_SCANCODE_RSHIFT, SCAN_RSHIFT},
	{SDL_SCANCODE_KP_MULTIPLY, SCAN_MULTIPLY},
	{SDL_SCANCODE_LALT, SCAN_LMENU},
	{SDL_SCANCODE_SPACE, SCAN_SPACE},
	{SDL_SCANCODE_CAPSLOCK, SCAN_CAPITAL},
	{SDL_SCANCODE_F1, SCAN_F1},
	{SDL_SCANCODE_F2, SCAN_F2},
	{SDL_SCANCODE_F3, SCAN_F3},
	{SDL_SCANCODE_F4, SCAN_F4},
	{SDL_SCANCODE_F5, SCAN_F5},
	{SDL_SCANCODE_F6, SCAN_F6},
	{SDL_SCANCODE_F7, SCAN_F7},
	{SDL_SCANCODE_F8, SCAN_F8},
	{SDL_SCANCODE_F9, SCAN_F9},
	{SDL_SCANCODE_F10, SCAN_F10},
	{SDL_SCANCODE_NUMLOCKCLEAR, SCAN_NUMLOCK},
	{SDL_SCANCODE_SCROLLLOCK, SCAN_SCROLL},
	{SDL_SCANCODE_KP_7, SCAN_NUMPAD7},
	{SDL_SCANCODE_KP_8, SCAN_NUMPAD8},
	{SDL_SCANCODE_KP_9, SCAN_NUMPAD9},
	{SDL_SCANCODE_KP_MINUS, SCAN_SUBTRACT},
	{SDL_SCANCODE_KP_4, SCAN_NUMPAD4},
	{SDL_SCANCODE_KP_5, SCAN_NUMPAD5},
	{SDL_SCANCODE_KP_6, SCAN_NUMPAD6},
	{SDL_SCANCODE_KP_PLUS, SCAN_ADD},
	{SDL_SCANCODE_KP_1, SCAN_NUMPAD1},
	{SDL_SCANCODE_KP_2, SCAN_NUMPAD2},
	{SDL_SCANCODE_KP_3, SCAN_NUMPAD3},
	{SDL_SCANCODE_KP_0, SCAN_NUMPAD0},
	{SDL_SCANCODE_KP_PERIOD, SCAN_DECIMAL},
	{SDL_SCANCODE_NONUSBACKSLASH, SCAN_OEM_102},
	{SDL_SCANCODE_F11, SCAN_F11},
	{SDL_SCANCODE_F12, SCAN_F12},
	{SDL_SCANCODE_F13, SCAN_F13},
	{SDL_SCANCODE_F14, SCAN_F14},
	{SDL_SCANCODE_F15, SCAN_F15},
	{SDL_SCANCODE_KP_EQUALS, SCAN_NUMPADEQUALS},
	{SDL_SCANCODE_KP_ENTER, SCAN_NUMPADENTER},
	{SDL_SCANCODE_RCTRL, SCAN_RCONTROL},
	{SDL_SCANCODE_KP_DIVIDE, SCAN_DIVIDE},
	{SDL_SCANCODE_PRINTSCREEN, SCAN_SYSRQ},
	{SDL_SCANCODE_RALT, SCAN_RMENU},
	{SDL_SCANCODE_PAUSE, SCAN_PAUSE},
	{SDL_SCANCODE_HOME, SCAN_HOME},
	{SDL_SCANCODE_UP, SCAN_UP},
	{SDL_SCANCODE_PAGEUP, SCAN_PRIOR},
	{SDL_SCANCODE_LEFT, SCAN_LEFT},
	{SDL_SCANCODE_RIGHT, SCAN_RIGHT},
	{SDL_SCANCODE_END, SCAN_END},
	{SDL_SCANCODE_DOWN, SCAN_DOWN},
	{SDL_SCANCODE_PAGEDOWN, SCAN_NEXT},
	{SDL_SCANCODE_INSERT, SCAN_INSERT},
	{SDL_SCANCODE_DELETE, SCAN_DELETE},
	{SDL_SCANCODE_LGUI, SCAN_LWIN},
	{SDL_SCANCODE_RGUI, SCAN_RWIN},
	{SDL_SCANCODE_APPLICATION, SCAN_APPS},
};

static const char arrowCursor[] = "Textures\\ArrowCursor.png";
static constexpr std::array<int, 4> invalidClip = {-1, -1, -1, -1};

static bool passesAlphaTest(RBX::Render::G3DRenderDevice::AlphaTest test, float reference, float alpha)
{
	switch (test) {
	case RBX::Render::G3DRenderDevice::ALPHA_GREATER:
		return alpha > reference;
	case RBX::Render::G3DRenderDevice::ALPHA_LESS:
		return alpha < reference;
	case RBX::Render::G3DRenderDevice::ALPHA_GEQUAL:
		return alpha >= reference;
	case RBX::Render::G3DRenderDevice::ALPHA_LEQUAL:
		return alpha <= reference;
	case RBX::Render::G3DRenderDevice::ALPHA_NOTEQUAL:
		return alpha != reference;
	case RBX::Render::G3DRenderDevice::ALPHA_EQUAL:
		return alpha == reference;
	case RBX::Render::G3DRenderDevice::ALPHA_NEVER_PASS:
		return false;
	default:
		return true;
	}
}

static unsigned scanCodeFromSdlScancode(unsigned sdlScancode)
{
	for (const ScanCodeEntry& entry : scanCodes) {
		if (static_cast<unsigned>(entry.sdlScancode) == sdlScancode) {
			return entry.scanCode;
		}
	}
	return 0;
}

static unsigned virtualKeyFromEvent(unsigned key, SDLKey keyCode)
{
	if (key >= 'a' && key <= 'z') {
		return 'A' + (key - 'a');
	}
	if (key >= '0' && key <= '9') {
		return key;
	}
	return virtualKeyFromKey(keyCode);
}

bool UserInput::isInsideViewport(const G3D::Vector2& offset) const
{
	G3D::Vector2 extent = m_viewportRect.center();
	return offset.x >= -extent.x && offset.x <= extent.x && offset.y >= -extent.y && offset.y <= extent.y;
}

G3D::Vector2int16 UserInput::viewportSize() const
{
	return G3D::Vector2int16(
		static_cast<G3D::int16>(m_viewportRect.width()), static_cast<G3D::int16>(m_viewportRect.height())
	);
}

bool UserInput::isMovementKeyDown() const
{
	return keyDown(SDLK_w) || keyDown(SDLK_s) || keyDown(SDLK_a) || keyDown(SDLK_d) || keyDown(SDLK_UP) ||
		   keyDown(SDLK_DOWN) || keyDown(SDLK_LEFT) || keyDown(SDLK_RIGHT);
}

bool UserInput::isKeyboardAcquired() const
{
	return m_focused && m_windowFocused;
}

void UserInput::setFocused(bool focused)
{
	std::scoped_lock lock(m_mutex);
	m_keyEvents.clear();
	m_focused = focused;
}

void UserInput::setKeyState(SDLKey key, bool down)
{
	std::scoped_lock lock(m_mutex);
	m_forcedKey = down ? key : SDLK_UNKNOWN;
}

void UserInput::setViewport(int width, int height, bool atScreenOrigin)
{
	std::scoped_lock lock(m_mutex);
	m_viewportRect = G3D::Rect2D(G3D::Vector2(width, height));
	m_atScreenOrigin = atScreenOrigin;
}

bool UserInput::isToolboxHiddenInGameLayout()
{
	if (theApp.mainFrame()->isGameLayout()) {
		if (ActiveDocView::activeDataModel()) {
			RBX::DataModel::Lock lock(ActiveDocView::activeDataModel());
			RBX::Verb* verb = ActiveDocView::activeDataModel()->getVerb("ToggleToolbox");
			if (verb) {
				return !verb->isChecked();
			}
		}
	}

	return false;
}

bool UserInput::wrapsCursor() const
{
	return m_wrapMode == WRAP_CENTER || m_movementKeyDown || m_toolboxHiddenInGameLayout;
}

void UserInput::applyMouseDelta(
	const G3D::Vector2& mouseDelta, G3D::Vector2& wrapMouseDelta, G3D::Vector2& offset
) const
{
	switch (m_wrapMode) {
	case WRAP_AUTO:
		if (m_movementKeyDown) {
			wrapCursorAtEdges(mouseDelta, wrapMouseDelta, offset, G3D::Vector2(viewportSize()));
		}
		else if (!m_toolboxHiddenInGameLayout) {
			moveCursorFree(mouseDelta, wrapMouseDelta, offset);
		}
		else if (m_atScreenOrigin) {
			wrapCursorHorizontalClampTop(mouseDelta, wrapMouseDelta, offset, viewportSize());
		}
		else {
			wrapCursorHorizontalSticky(mouseDelta, wrapMouseDelta, offset, viewportSize());
		}
		break;
	case WRAP_CENTER:
		wrapCursorCenter(mouseDelta, wrapMouseDelta, offset);
		break;
	}
}

bool UserInput::advance(const MouseEvent& event, G3D::Vector2& offset, G3D::Vector2& wrapMouseDelta) const
{
	bool moved = false;

	switch (event.type) {
	case MouseEvent::Type::Position:
		offset = event.value - m_viewportRect.center();
		moved = true;
		break;
	case MouseEvent::Type::Delta:
		if (event.value.x != 0.0f && isInsideViewport(offset)) {
			moved = true;
			applyMouseDelta(G3D::Vector2(event.value.x, 0.0f), wrapMouseDelta, offset);
		}
		if (event.value.y != 0.0f && isInsideViewport(offset)) {
			moved = true;
			applyMouseDelta(G3D::Vector2(0.0f, event.value.y), wrapMouseDelta, offset);
		}
		break;
	case MouseEvent::Type::Button:
	case MouseEvent::Type::Wheel:
		if (event.absolute) {
			offset = event.value - m_viewportRect.center();
		}
		break;
	}

	return moved;
}

G3D::Vector2 UserInput::pendingOffset() const
{
	G3D::Vector2 offset = m_cursorOffset;
	G3D::Vector2 wrapMouseDelta(0.0f, 0.0f);

	for (const MouseEvent& event : m_mouseEvents) {
		advance(event, offset, wrapMouseDelta);
	}

	return offset;
}

void UserInput::processEvent(const RBX::Platform::Event& event)
{
	using Type = RBX::Platform::Event::Type;

	std::scoped_lock lock(m_mutex);

	switch (event.type) {
	case Type::KeyDown:
	case Type::KeyUp:
		if (unsigned scanCode = scanCodeFromSdlScancode(event.scancode)) {
			bool down = event.type == Type::KeyDown;
			m_deviceKeys[scanCode] = down ? 0x80 : 0;
			m_keyEvents.push_back({scanCode, event.key, down});
		}
		break;
	case Type::ButtonDown:
	case Type::ButtonUp:
		if (event.button != RBX::Platform::Button::Other) {
			m_mouseEvents.push_back(
				{MouseEvent::Type::Button,
				 !m_captured,
				 event.button == RBX::Platform::Button::Left,
				 event.type == Type::ButtonDown,
				 G3D::Vector2(event.x, event.y)}
			);
		}
		break;
	case Type::Motion:
		if (m_captured) {
			m_mouseEvents.push_back(
				{MouseEvent::Type::Delta, false, false, false, G3D::Vector2(event.deltaX, event.deltaY)}
			);
		}
		else {
			m_pointer = G3D::Vector2(event.x, event.y);
			m_mouseEvents.push_back({MouseEvent::Type::Position, true, false, false, m_pointer});
		}
		break;
	case Type::Wheel:
		if (event.deltaY != 0.0f) {
			m_mouseEvents.push_back(
				{MouseEvent::Type::Wheel, !m_captured, false, event.deltaY > 0.0f, G3D::Vector2(event.x, event.y)}
			);
		}
		break;
	case Type::FocusGained:
		m_keyEvents.clear();
		m_windowFocused = true;
		break;
	case Type::FocusLost:
		m_keyEvents.clear();
		m_windowFocused = false;
		break;
	default:
		break;
	}
}

void UserInput::updateCapture()
{
	const bool toolboxHiddenInGameLayout = isToolboxHiddenInGameLayout();

	std::scoped_lock lock(m_mutex);
	m_toolboxHiddenInGameLayout = toolboxHiddenInGameLayout;

	if (m_centerRequested) {
		m_centerRequested = false;
		if (!m_captured && m_window.hovered()) {
			std::erase_if(m_mouseEvents, [](const MouseEvent& event) {
				return event.type == MouseEvent::Type::Position;
			});
			for (MouseEvent& event : m_mouseEvents) {
				event.absolute = false;
			}

			m_pointer = m_viewportRect.center();
			m_window.warpMouse(m_pointer.x, m_pointer.y);
		}
	}

	const G3D::Vector2 offset = pendingOffset();
	if (isKeyboardAcquired() && m_window.hovered() && wrapsCursor() && isInsideViewport(offset)) {
		const G3D::Vector2 pointer = m_viewportRect.center() + offset;
		if (m_window.pinMouse(pointer.x, pointer.y)) {
			m_captured = true;
			m_pointer = pointer;
		}
	}
	else {
		releaseMouse();
	}

	updateCursor();
}

void UserInput::releaseMouse()
{
	std::scoped_lock lock(m_mutex);

	if (m_captured) {
		m_pointer = m_viewportRect.center() + pendingOffset();

		m_captured = false;
		m_window.unpinMouse();
		m_window.warpMouse(m_pointer.x, m_pointer.y);
		updateCursor();
	}
}

void UserInput::processKeyboardEvents()
{
	std::vector<KeyEvent> events;
	events.swap(m_keyEvents);

	RBX::DataModel::Lock dataModelLock(m_dataModel);
	for (const KeyEvent& event : events) {
		SDLMod mod = modifiersFromKeyState(m_keys);
		SDLKey key = keyFromScanCode(event.scanCode);
		bool handled = false;
		if (event.down) {
			unsigned virtualKey = virtualKeyFromEvent(event.key, key);

			if (virtualKey == VKEY_SNAPSHOT) {
				theApp.mainFrame()->postCommand(ID_PRINT_SCREEN);
			}
			else if (virtualKey == VKEY_F1 || virtualKey == VKEY_F4 || !theApp.mainFrame()->isGameLayout()) {
				bool alt = mod & KMOD_ALT;
				bool control = mod & KMOD_CTRL;
				bool shift = mod & KMOD_SHIFT;
				for (const Accelerator& accel : m_accelerators) {
					if (accel.key == virtualKey && accel.alt == alt && accel.control == control &&
						accel.shift == shift) {
						theApp.mainFrame()->postCommand(accel.command);
						handled = true;
						break;
					}
				}
			}
		}

		if (!handled) {
			m_dataModel->processGui(
				RBX::UIEvent(this, event.down ? RBX::UIEvent::KEY_DOWN : RBX::UIEvent::KEY_UP, key, mod)
			);
		}
	}
}

void UserInput::sendMouseEvent(RBX::UIEvent::EventType eventType, const G3D::Vector2& position)
{
	G3D::Vector2int16 windowSize(m_viewportRect.width(), m_viewportRect.height());
	G3D::Vector2int16 mousePosition(position);
	RBX::UIEvent event(this, eventType, mousePosition, windowSize);

	RBX::DataModel::Lock lock(m_dataModel);
	m_dataModel->processGui(event);
}

G3D::ReferenceCountedPointer<RBX::TextureProxyBase> UserInput::getGameCursor(RBX::Adorn*)
{
	return nullptr;
}

G3D::Vector2 UserInput::getCursorPosition()
{
	std::scoped_lock lock(m_mutex);

	if (RBX::FrameInterpolator::isRendering()) {
		return m_viewportRect.center() + pendingOffset();
	}

	return m_viewportRect.center() + m_cursorOffset;
}

bool UserInput::keyDown(SDLKey key) const
{
	std::scoped_lock lock(m_mutex);

	if (m_forcedKey != SDLK_UNKNOWN && key == m_forcedKey) {
		return true;
	}

	return m_keys[scanCodeFromKey(key)] & 0x80;
}

void UserInput::processMouseEvents()
{
	std::vector<MouseEvent> events;
	events.swap(m_mouseEvents);

	G3D::Vector2 wrapMouseDelta(0.0f, 0.0f);
	bool moved = false;
	for (const MouseEvent& event : events) {
		if (event.type == MouseEvent::Type::Delta) {
			m_movementKeyDown = isMovementKeyDown();
		}

		if (advance(event, m_cursorOffset, wrapMouseDelta)) {
			moved = true;
		}

		switch (event.type) {
		case MouseEvent::Type::Button:
			if (event.left) {
				sendMouseEvent(
					event.down ? RBX::UIEvent::MOUSE_LEFT_BUTTON_DOWN : RBX::UIEvent::MOUSE_LEFT_BUTTON_UP,
					getCursorPosition()
				);
			}
			else {
				sendMouseEvent(
					event.down ? RBX::UIEvent::MOUSE_RIGHT_BUTTON_DOWN : RBX::UIEvent::MOUSE_RIGHT_BUTTON_UP,
					getCursorPosition()
				);
			}
			break;
		case MouseEvent::Type::Wheel:
			sendMouseEvent(
				event.down ? RBX::UIEvent::MOUSE_WHEEL_FORWARD : RBX::UIEvent::MOUSE_WHEEL_BACKWARD, getCursorPosition()
			);
			break;
		default:
			break;
		}
	}

	if (wrapMouseDelta != G3D::Vector2::zero()) {
		RBX::DataModel::Lock lock(m_dataModel);
		m_dataModel->getWorkspace()->onWrapMouse(wrapMouseDelta);
		sendMouseEvent(RBX::UIEvent::MOUSE_DELTA, wrapMouseDelta);
	}

	if (moved) {
		sendMouseEvent(RBX::UIEvent::MOUSE_MOVE, getCursorPosition());
	}
}

void UserInput::onEvent(const RBX::RunService* source, RBX::Heartbeat event)
{
	std::scoped_lock lock(m_mutex);

	processMouseEvents();

	if (isKeyboardAcquired()) {
		std::memcpy(m_keys, m_deviceKeys, sizeof(m_keys));
		processKeyboardEvents();
	}

	m_movementKeyDown = isMovementKeyDown();
}

const UserInput::CursorImage* UserInput::loadCursor(RBX::Adorn* adorn, const RBX::ContentId& cursorId)
{
	std::string fileName;
	G3D::Rect2D size;
	try {
		fileName = RBX::ContentProvider::singleton().getFile(cursorId);
		size = adorn->getTextureSize(adorn->createTextureProxy(fileName));
	}
	catch (...) {
		return nullptr;
	}

	const int width = static_cast<int>(size.width());
	const int height = static_cast<int>(size.height());
	auto key = std::make_tuple(fileName, width, height);

	auto found = m_cursorImages.find(key);
	if (found != m_cursorImages.end()) {
		return found->second.get();
	}

	std::unique_ptr<CursorImage> cursor;
	if (width > 0 && height > 0) {
		try {
			cursor = std::make_unique<CursorImage>(G3D::GImage(fileName), width, height);
			cursor->source.convertToRGBA();
		}
		catch (...) {
			cursor.reset();
		}
	}

	return m_cursorImages.emplace(std::move(key), std::move(cursor)).first->second.get();
}

void UserInput::resampleCursor()
{
	const G3D::GImage& source = m_cursorImage->source;
	const int width = m_cursorImage->width;
	const int height = m_cursorImage->height;

	m_cursorTexture.resize(static_cast<size_t>(width) * height * 4);
	if (source.width == width && source.height == height) {
		std::copy_n(source.byte(), m_cursorTexture.size(), m_cursorTexture.begin());
	}
	else if (m_cursorRaster.linearResample) {
		Ogre::Image::scale(
			Ogre::PixelBox(source.width, source.height, 1, Ogre::PF_BYTE_RGBA, const_cast<uint8_t*>(source.byte())),
			Ogre::PixelBox(width, height, 1, Ogre::PF_BYTE_RGBA, m_cursorTexture.data()),
			Ogre::Image::FILTER_BILINEAR
		);
	}
	else {
		RBX::Render::G3DTexture::scaleImage(
			4, source.width, source.height, source.byte(), width, height, m_cursorTexture.data()
		);
	}
}

static float coverage(float center, float low, float high, bool multisampled)
{
	if (multisampled) {
		return std::clamp(std::min(center + 0.5f, high) - std::max(center - 0.5f, low), 0.0f, 1.0f);
	}
	return low <= center && center < high ? 1.0f : 0.0f;
}

void UserInput::updateCursor()
{
	if (!m_cursorImage) {
		return;
	}

	const int width = m_cursorImage->width;
	const int height = m_cursorImage->height;
	const CursorRaster& raster = m_cursorRaster;
	const float left = raster.offset.x - width * 0.5f;
	const float top = raster.offset.y - height * 0.5f;
	const int originX = static_cast<int>(std::floor(left)) - 1;
	const int originY = static_cast<int>(std::floor(top)) - 1;
	const int columns = width + 3;
	const int rows = height + 3;

	const int screenX = static_cast<int>(std::floor(m_pointer.x)) + originX;
	const int screenY = static_cast<int>(std::floor(m_pointer.y)) + originY;
	const std::array<int, 4> clip = {
		std::clamp(-screenX, 0, columns),
		std::clamp(-screenY, 0, rows),
		std::clamp(static_cast<int>(m_viewportRect.width()) - screenX, 0, columns),
		std::clamp(static_cast<int>(m_viewportRect.height()) - screenY, 0, rows),
	};
	if (m_cursor && clip == m_cursorClip) {
		return;
	}
	if (m_cursorTexture.empty()) {
		resampleCursor();
	}
	if (m_cursorPixels.empty()) {
		rasterizeCursor(left, top, originX, originY, columns, rows);
	}

	std::vector<uint8_t> pixels(m_cursorPixels.size(), 0);
	for (int row = clip[1]; row < clip[3]; row++) {
		const size_t start = (static_cast<size_t>(row) * columns + clip[0]) * 4;
		const size_t end = (static_cast<size_t>(row) * columns + clip[2]) * 4;
		std::copy(m_cursorPixels.begin() + start, m_cursorPixels.begin() + end, pixels.begin() + start);
	}

	auto cursor =
		std::make_unique<RBX::Platform::Cursor>(std::as_bytes(std::span(pixels)), columns, rows, -originX, -originY);
	m_window.setCursor(cursor.get());
	m_cursor = std::move(cursor);
	m_cursorClip = clip;
}

void UserInput::rasterizeCursor(float left, float top, int originX, int originY, int columns, int rows)
{
	const int width = m_cursorImage->width;
	const int height = m_cursorImage->height;
	const CursorRaster& raster = m_cursorRaster;
	const auto texel = [&](int x, int y) {
		const size_t index =
			(static_cast<size_t>(std::clamp(y, 0, height - 1)) * width + std::clamp(x, 0, width - 1)) * 4;
		return &m_cursorTexture[index];
	};

	m_cursorPixels.assign(static_cast<size_t>(columns) * rows * 4, 0);
	for (int row = 0; row < rows; row++) {
		const float centerY = originY + row + raster.pixelCenter.y;
		const float coveredY = coverage(centerY, top, top + height, raster.multisampled);
		if (coveredY == 0.0f) {
			continue;
		}

		const float sampleY = centerY - top - 0.5f;
		const int texelY = static_cast<int>(std::floor(sampleY));
		const float fractionY = sampleY - texelY;

		for (int column = 0; column < columns; column++) {
			const float centerX = originX + column + raster.pixelCenter.x;
			const float covered = coveredY * coverage(centerX, left, left + width, raster.multisampled);
			if (covered == 0.0f) {
				continue;
			}

			const float sampleX = centerX - left - 0.5f;
			const int texelX = static_cast<int>(std::floor(sampleX));
			const float fractionX = sampleX - texelX;
			const uint8_t* corners[4] = {
				texel(texelX, texelY),
				texel(texelX + 1, texelY),
				texel(texelX, texelY + 1),
				texel(texelX + 1, texelY + 1)
			};
			const float weights[4] = {
				(1 - fractionX) * (1 - fractionY),
				fractionX * (1 - fractionY),
				(1 - fractionX) * fractionY,
				fractionX * fractionY
			};

			float sample[4] = {};
			for (int corner = 0; corner < 4; corner++) {
				for (int channel = 0; channel < 4; channel++) {
					sample[channel] += corners[corner][channel] * weights[corner];
				}
			}
			if (!passesAlphaTest(raster.alphaTest, raster.alphaReference, sample[3] / 255.0f)) {
				continue;
			}

			uint8_t* pixel = &m_cursorPixels[(static_cast<size_t>(row) * columns + column) * 4];
			for (int channel = 0; channel < 3; channel++) {
				pixel[channel] = static_cast<uint8_t>(std::lround(sample[channel]));
			}
			pixel[3] = static_cast<uint8_t>(std::lround(sample[3] * covered));
		}
	}
}

void UserInput::setCursorId(RBX::Adorn* adorn, const RBX::TextureId& cursorId)
{
	std::scoped_lock lock(m_mutex);

	if (m_cursorId != cursorId) {
		m_cursorId = cursorId;

		m_cursorImage = loadCursor(adorn, cursorId);
		if (!m_cursorImage) {
			m_cursorImage = loadCursor(adorn, RBX::ContentId::fromAssets(arrowCursor));
		}

		m_cursorTexture.clear();
		m_cursorPixels.clear();
		if (m_cursorImage) {
			m_cursorClip = invalidClip;
			updateCursor();
		}
		else {
			m_window.setCursor(nullptr);
			m_cursor.reset();
		}
	}
}

void UserInput::setCursorRaster(const CursorRaster& raster)
{
	std::scoped_lock lock(m_mutex);

	if (raster != m_cursorRaster) {
		if (raster.linearResample != m_cursorRaster.linearResample) {
			m_cursorTexture.clear();
		}
		m_cursorRaster = raster;
		m_cursorPixels.clear();
		m_cursorClip = invalidClip;
		updateCursor();
	}
}

void UserInput::setWrapMode(WrapMode wrapMode)
{
	std::scoped_lock lock(m_mutex);
	m_wrapMode = wrapMode;
}

void UserInput::centerCursor()
{
	std::scoped_lock lock(m_mutex);
	m_cursorOffset = G3D::Vector2::zero();
	m_centerRequested = true;
}

UserInput::~UserInput()
{
	if (m_dataModel) {
		RBX::stopListening(
			m_dataModel->find<RBX::RunService>(), static_cast<RBX::Listener<RBX::RunService, RBX::Heartbeat>*>(this)
		);
	}

	releaseMouse();
	m_window.setCursor(nullptr);
}

UserInput::UserInput(RBX::Platform::Window& window, RBX::DataModel* dataModel)
	: m_window(window), m_atScreenOrigin(false), m_wrapMode(WRAP_AUTO), m_captured(false), m_centerRequested(false),
	  m_focused(false), m_windowFocused(window.focused()), m_movementKeyDown(false), m_toolboxHiddenInGameLayout(false),
	  m_deviceKeys{}, m_keys{}, m_forcedKey(SDLK_UNKNOWN), m_dataModel(RBX::shared_from(dataModel))
{
	for (const Resources::Accelerator& accel : Resources::accelerators(mainResourceId)) {
		m_accelerators.push_back(
			{accel.key,
			 accel.id,
			 (accel.flags & Resources::ACCEL_SHIFT) != 0,
			 (accel.flags & Resources::ACCEL_CONTROL) != 0,
			 (accel.flags & Resources::ACCEL_ALT) != 0}
		);
	}

	if (dataModel) {
		RBX::startListening(
			dataModel->create<RBX::RunService>(), static_cast<RBX::Listener<RBX::RunService, RBX::Heartbeat>*>(this)
		);
	}
}
