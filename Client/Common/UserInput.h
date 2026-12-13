#ifndef USERINPUT_H
#define USERINPUT_H

#include "platform/Window.h"
#include "renderlib/G3DRenderDevice.h"
#include "util/Events.h"
#include "util/RunStateOwner.h"
#include "util/TextureId.h"
#include "util/UIEvent.h"
#include "util/UserInputBase.h"

#include <G3D/GImage.h>
#include <G3D/Rect2D.h>
#include <G3D/Vector2.h>
#include <array>
#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <tuple>
#include <vector>

namespace RBX {
class DataModel;
}

class UserInput : public RBX::UserInputBase, public RBX::Listener<RBX::RunService, RBX::Heartbeat>
{
public:
	struct Accelerator
	{
		unsigned key;
		unsigned command;
		bool shift;
		bool control;
		bool alt;
	};

	class Host
	{
	public:
		virtual bool isGameLayout() const = 0;
		virtual std::shared_ptr<RBX::DataModel> activeDataModel() const = 0;
		virtual std::vector<Accelerator> accelerators() const = 0;
		virtual void postCommand(unsigned id) = 0;

	protected:
		~Host() = default;
	};

	struct CursorRaster
	{
		RBX::Render::G3DRenderDevice::AlphaTest alphaTest = RBX::Render::G3DRenderDevice::ALPHA_ALWAYS_PASS;
		float alphaReference = 0.0f;
		G3D::Vector2 offset;
		G3D::Vector2 pixelCenter = G3D::Vector2(0.5f, 0.5f);
		bool multisampled = false;
		bool linearResample = false;

		bool operator==(const CursorRaster&) const = default;
	};

	UserInput(Host& host, RBX::Platform::Window& window, RBX::DataModel* dataModel);
	~UserInput() override;

	void setWrapMode(WrapMode wrapMode) override;
	WrapMode getWrapMode() const override { return m_wrapMode; }
	void centerCursor() override;
	bool keyDown(SDLKey key) const override;
	void setKeyState(SDLKey key, bool down) override;
	void setCursorId(RBX::Adorn* adorn, const RBX::TextureId& cursorId) override;
	void setCursorRaster(const CursorRaster& raster);

	void processEvent(const RBX::Platform::Event& event);
	void setFocused(bool focused);
	void setViewport(int width, int height, bool atScreenOrigin);
	void updateCapture();
	void releaseMouse();

protected:
	G3D::Vector2 getCursorPosition() override;
	G3D::ReferenceCountedPointer<RBX::TextureProxyBase> getGameCursor(RBX::Adorn* adorn) override;

	void onEvent(const RBX::RunService* source, RBX::Heartbeat event) override;

private:
	struct MouseEvent
	{
		enum class Type : unsigned char
		{
			Position,
			Delta,
			Button,
			Wheel,
		};

		Type type;
		bool absolute;
		bool left;
		bool down;
		G3D::Vector2 value;
	};

	struct CursorImage
	{
		G3D::GImage source;
		int width;
		int height;
	};

	struct KeyEvent
	{
		unsigned scanCode;
		unsigned key;
		bool down;
	};

	bool isInsideViewport(const G3D::Vector2& offset) const;
	G3D::Vector2int16 viewportSize() const;
	bool isMovementKeyDown() const;
	bool isKeyboardAcquired() const;
	bool isToolboxHiddenInGameLayout() const;
	bool wrapsCursor() const;
	void applyMouseDelta(const G3D::Vector2& mouseDelta, G3D::Vector2& wrapMouseDelta, G3D::Vector2& offset) const;
	bool advance(const MouseEvent& event, G3D::Vector2& offset, G3D::Vector2& wrapMouseDelta) const;
	G3D::Vector2 pendingOffset() const;
	void processKeyboardEvents();
	void processMouseEvents();
	void sendMouseEvent(RBX::UIEvent::EventType eventType, const G3D::Vector2& position);
	const CursorImage* loadCursor(RBX::Adorn* adorn, const RBX::ContentId& cursorId);
	void resampleCursor();
	void updateCursor();
	void rasterizeCursor(float left, float top, int originX, int originY, int columns, int rows);

	mutable std::recursive_mutex m_mutex;
	Host& m_host;
	RBX::Platform::Window& m_window;
	std::vector<Accelerator> m_accelerators;
	G3D::Rect2D m_viewportRect;
	bool m_atScreenOrigin;
	WrapMode m_wrapMode;
	G3D::Vector2 m_cursorOffset;
	G3D::Vector2 m_pointer;
	std::vector<MouseEvent> m_mouseEvents;
	std::vector<KeyEvent> m_keyEvents;
	bool m_captured;
	bool m_centerRequested;
	bool m_focused;
	bool m_windowFocused;
	bool m_movementKeyDown;
	bool m_toolboxHiddenInGameLayout;
	unsigned char m_deviceKeys[0x100];
	unsigned char m_keys[0x100];
	SDLKey m_forcedKey;
	RBX::TextureId m_cursorId;
	std::map<std::tuple<std::string, int, int>, std::unique_ptr<CursorImage>> m_cursorImages;
	const CursorImage* m_cursorImage = nullptr;
	std::vector<uint8_t> m_cursorTexture;
	std::vector<uint8_t> m_cursorPixels;
	std::unique_ptr<RBX::Platform::Cursor> m_cursor;
	std::array<int, 4> m_cursorClip{};
	CursorRaster m_cursorRaster;
	std::shared_ptr<RBX::DataModel> m_dataModel;
};

#endif // USERINPUT_H
