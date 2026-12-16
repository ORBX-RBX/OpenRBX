#ifndef ROBLOX_H
#define ROBLOX_H

#include "App.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

class CHtmlView;
class CRobloxDoc;
class CRobloxView;
class CWorkspace;
class ErrorUploader;
class MainLogManager;

namespace RBX {
namespace Platform {
class Video;
class Window;
} // namespace Platform

#ifdef __EMSCRIPTEN__
namespace Security {
class Impersonator;
}
#endif
} // namespace RBX

class CRobloxApp : public CApp::Host
{
public:
	CRobloxApp();
	~CRobloxApp();

	int run(int argc, char** argv);

	const char* appName() const;
	RBX::Platform::Video& video() const { return *m_video; }
	RBX::Platform::Window& mainWindow() const;
	const std::string& baseUrl() const { return m_baseUrl; }
	bool isFullScreen() const;
	void attach(RBX::Platform::Window& window);
	void post(std::function<void()> function);
	void post(std::weak_ptr<bool> alive, std::function<void()> function);
	void postCommand(unsigned id);
	void addFrame(std::unique_ptr<CHtmlView> frame);
	void closeFrame(CHtmlView* frame);
	void warning(const std::string& title, const std::string& text);
	void quit();

	const std::string& version() const override { return m_version; }
	MainLogManager& logManager() override { return *m_logManager; }
	ErrorUploader& errorUploader() override { return *m_errorUploader; }
	std::string siteBaseUrl() const override { return m_baseUrl; }
	bool launchIDE() override { return false; }
	std::shared_ptr<CWorkspace> playWorkspace() override;

private:
	bool initInstance(int argc, char** argv);
	bool onIdle(double& waitSeconds);
	void exitInstance();
#ifdef __EMSCRIPTEN__
	void idle();
#endif
	void initialUpdate();
	void reportCrashes();
	void setFullScreen(bool fullScreen);
	void updateMaximumSize();
	void restorePlacement(RBX::Platform::Window& window);
	void savePlacement();
	void executeCommand(unsigned id);
	void runPosted();

	std::unique_ptr<MainLogManager> m_logManager;
	std::unique_ptr<ErrorUploader> m_errorUploader;
	std::unique_ptr<RBX::Platform::Video> m_video;
	std::unique_ptr<CRobloxDoc> m_document;
	std::unique_ptr<CRobloxView> m_view;
	std::vector<std::unique_ptr<CHtmlView>> m_frames;
	std::mutex m_postedMutex;
	std::vector<std::function<void()>> m_posted;
	std::string m_baseUrl;
	std::string m_version;
	uint64_t m_nextTimer = 0;
#ifdef __EMSCRIPTEN__
	std::unique_ptr<RBX::Security::Impersonator> m_impersonator;
#endif
	bool m_running = false;
};

#endif // ROBLOX_H
