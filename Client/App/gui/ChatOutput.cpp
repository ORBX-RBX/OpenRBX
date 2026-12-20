#include "gui/ChatOutput.h"

#include "network/Player.h"
#include "network/Players.h"
#include "util/Color.h"
#include "util/Hash.h"
#include "util/Utilities.h"
#include "v8datamodel/GameSettings.h"
#include "v8datamodel/SafeChat.h"
#include "v8datamodel/Team.h"
#include "v8datamodel/Teams.h"
#include "v8datamodel/Value.h"
#include "v8tree/Service.h"

#include <algorithm>
#include <cctype>
#include <vector>

namespace RBX {

namespace {

size_t utf8CharCount(const std::string& s)
{
	size_t n = 0;
	for (unsigned char c : s) {
		if ((c & 0xC0) != 0x80) {
			++n;
		}
	}
	return n;
}

bool isAsciiAlphaNum(char c)
{
	return std::isalnum(static_cast<unsigned char>(c)) != 0;
}

std::string censorChatMessage(const std::string& input)
{
	std::string out = input;

	// Korean profanity (UTF-8 byte sequences, ASCII-only source)
	static const char* const kKoBad[] = {
		"\xEA\xB0\x9C\xEC\x83\x88\xEB\x81\xBC",
		"\xEC\x94\xA8\xEB\xB0\x9C",
		"\xEC\x8B\x9C\xEB\xB0\x9C",
		"\xEC\x94\xA8\xED\x8C\x94",
		"\xEC\x8B\x9C\xED\x8C\x94",
		"\xEC\x94\xB9\xEC\x83\x88\xEB\x81\xBC",
		"\xEC\x94\xB9\xEC\x83\x88",
		"\xEB\xB3\x91\xEC\x8B\xA0",
		"\xEB\xB8\x95\xEC\x8B\xA0",
		"\xEC\xA7\x80\xEB\x9E\x84",
		"\xEC\xA1\xB4\xEB\x82\x98",
		"\xEC\xA1\xB8\xEB\x9D\xBC",
		"\xEC\x83\x88\xEB\x81\xBC",
		"\xEB\xAF\xB8\xEC\xB9\x9C\xEB\x86\x88",
		"\xEB\xAF\xB8\xEC\xB9\x9C\xEB\x85\x84",
		"\xEA\xB0\x9C\xEB\x85\x84",
		"\xEA\xB0\x9C\xEB\x86\x88",
		"\xEC\xB0\xBD\xEB\x85\x80",
		"\xEA\xB1\xB8\xEB\xA0\x88",
		"\xEB\x8A\x90\xEA\xB8\x88\xEB\xA7\x88",
		"\xEB\x8A\x90\xEA\xB8\x88",
		"\xEB\x8B\x88\xEC\x95\xA0\xEB\xAF\xB8",
		"\xEC\x95\xA0\xEB\xAF\xB8",
		"\xEC\x95\xA0\xEB\xB9\x84",
		"\xEC\xA2\x86\xEA\xB9\x8C",
		"\xEC\xA2\x86\xEA\xB0\x99",
		"\xEC\xA2\x86",
		"\xEB\xB3\xB4\xEC\xA7\x80",
		"\xEC\x9E\x90\xEC\xA7\x80",
		"\xEA\xBA\xBC\xEC\xA0\xB8",
		"\xEB\x8B\xA5\xEC\xB3\x90",
		"\xEC\x97\xBF\xEB\xA8\xB9\xEC\x96\xB4",
		"\xE3\x85\x85\xE3\x85\x82",
		"\xE3\x85\x86\xE3\x85\x82",
		"\xE3\x85\x82\xE3\x85\x85",
		"\xE3\x85\x88\xE3\x84\xB9",
		"\xE3\x85\x84",
	};
	for (const char* bad : kKoBad) {
		std::string pat(bad);
		std::string stars(utf8CharCount(pat), '*');
		size_t pos = 0;
		while ((pos = out.find(pat, pos)) != std::string::npos) {
			out.replace(pos, pat.size(), stars);
			pos += stars.size();
		}
	}

	// English profanity (case-insensitive word-boundary match)
	static const char* const kEnBad[] = {
		"motherfucker", "motherfucking", "bullshit", "fucking", "fucker", "fucked", "fuck",
		"shitty", "shit", "bitches", "bitch", "asshole", "bastard", "cunt", "dick",
		"pussy", "slut", "whore", "nigger", "nigga", "faggot", "retarded", "retard", "kys"
	};
	std::string lower = out;
	std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char c) {
		return static_cast<char>(std::tolower(c));
	});
	for (const char* bad : kEnBad) {
		std::string pat(bad);
		size_t pos = 0;
		while ((pos = lower.find(pat, pos)) != std::string::npos) {
			bool leftOk = (pos == 0) || !isAsciiAlphaNum(lower[pos - 1]);
			bool rightOk = (pos + pat.size() >= lower.size()) || !isAsciiAlphaNum(lower[pos + pat.size()]);
			if (leftOk && rightOk) {
				for (size_t k = 0; k < pat.size(); ++k) {
					out[pos + k] = '*';
					lower[pos + k] = '*';
				}
			}
			pos += pat.size();
		}
	}
	return out;
}

bool isChatModeNone(Network::Player* localPlayer)
{
	if (!localPlayer) {
		return false;
	}
	if (Instance* inst = localPlayer->findFirstChildByName("VentusChatMode")) {
		if (auto* sv = dynamic_cast<Value<std::string, sStringValue>*>(inst)) {
			return sv->getValue() == "none";
		}
	}
	return false;
}

} // namespace

ChatLine::~ChatLine() = default;

ChatOutput::ChatOutput() : runService(nullptr), players(nullptr), time(0)
{
}

void ChatOutput::removeOldest()
{
	ChatLine* line = fifo.front();
	fifo.pop_front();
	delete line;
}

bool ChatOutput::frontIsOld()
{
	return !fifo.empty() && fifo.front()->dieTime < time;
}

void ChatOutput::onEvent(const RunService* source, Heartbeat event)
{
	time += event.step;

	while (frontIsOld()) {
		removeOldest();
	}
}

ChatOutput::~ChatOutput()
{
	while (!fifo.empty()) {
		removeOldest();
	}
}

void ChatOutput::render2d(Adorn* adorn)
{
	Rect rect = getMyRect();
	G3D::Vector2 pos(rect.low.x, rect.low.y - fifo.size() * 12);

	for (size_t i = 0; i < fifo.size(); i++) {
		std::string user = fifo[i]->user + "; ";
		G3D::Vector2 userSize = adorn->get2DStringBounds(user, 12, Adorn::PROPORTIONAL_SPACING);
		G3D::Vector2 messageSize = adorn->get2DStringBounds(fifo[i]->message, 12, Adorn::PROPORTIONAL_SPACING);
		float userWidth = std::max(userSize.x + 4, 20.0f);

		adorn->rect2d(
			G3D::Rect2D::xyxy(
				G3D::Vector2(pos.x - 2, pos.y + 1),
				G3D::Vector2(pos.x + userWidth + messageSize.x + 2, pos.y + userSize.y - 1)
			),
			translucentBackdrop()
		);

		G3D::Color3 messageColor = G3D::Color3::white();
		if (fifo[i]->profane) {
			messageColor = G3D::Color3::red();
		}

		adorn->drawFont2D(
			user,
			pos,
			12,
			G3D::Color4(fifo[i]->userColor),
			G3D::Color4::clear(),
			Adorn::XALIGN_LEFT,
			Adorn::YALIGN_TOP,
			Adorn::PROPORTIONAL_SPACING
		);
		adorn->drawFont2D(
			fifo[i]->message,
			G3D::Vector2(pos.x + userWidth, pos.y),
			12,
			G3D::Color4(messageColor),
			G3D::Color4::clear(),
			Adorn::XALIGN_LEFT,
			Adorn::YALIGN_TOP,
			Adorn::PROPORTIONAL_SPACING
		);

		pos.y += 14;
	}
}

ChatLine::ChatLine(Network::Player* player, const std::string& message, float dieTime)
	: message(message), dieTime(dieTime), profane(false)
{
	user = player->getName();

	Teams* teams = ServiceProvider::find<Teams>(player);

	if (teams && teams->isTeamGame()) {
		if (!player->getNeutral()) {
			Team* team = teams->getTeamFromPlayer(player);

			if (team) {
				userColor = team->getTeamColor().color3();
			}
			else {
				userColor = G3D::Color3::black();
			}
		}
		else {
			userColor = G3D::Color3::white();
		}
	}
	else {
		userColor = Color::colorFromIndex8(Hash::hash(user) & 7);
	}
}

bool ChatOutput::ParseCommand(Network::ChatMessage chatMessage)
{
	std::vector<std::string> tokens = tokenize(chatMessage.message, " -_/,");

	if (tokens.size() == 0) {
		return false;
	}

	toLower(tokens[0]);

	if (tokens[0] == "sc") {
		std::string message = SafeChat::singleton().getMessage(tokens);
		fifo.push_back(new ChatLine(chatMessage.source.get(), message, time + 60));
		return true;
	}
	if (tokens[0] == "e" || tokens[0] == "emote") {
		return true;
	}

	return false;
}

void ChatOutput::onServiceProvider(const ServiceProvider* oldProvider, const ServiceProvider* newProvider)
{
	stopListening<RunService, Heartbeat>(runService, this);
	stopListening<Network::Players, Network::ChatMessage>(players, this);

	GuiItem::onServiceProvider(oldProvider, newProvider);

	runService = newProvider ? newProvider->create<RunService>() : nullptr;
	players = newProvider ? newProvider->create<Network::Players>() : nullptr;

	startListening<RunService, Heartbeat>(runService, this);
	startListening<Network::Players, Network::ChatMessage>(players, this);
}

void ChatOutput::onEvent(const Network::Players* source, Network::ChatMessage event)
{
	while (fifo.size() > GameSettings::singleton().chatScrollLength) {
		removeOldest();
	}

	if (event.message.size() > 0 && event.message[0] == '/') {
		if (ParseCommand(event) == true) {
			return;
		}
	}

	Network::Player* localPlayer = players->getLocalPlayer();

	if (localPlayer && localPlayer->getSuperSafeChat()) {
		return;
	}

	std::string displayMsg = event.message;
	if (!isChatModeNone(localPlayer)) {
		displayMsg = censorChatMessage(displayMsg);
		if (displayMsg == event.message && filter.ContainsProfanity(event.message)) {
			// Fallback mask for any additional word caught by the legacy engine filter
			displayMsg.assign(std::max<size_t>(3, utf8CharCount(event.message)), '*');
		}
	}

	ChatLine* line = new ChatLine(event.source.get(), displayMsg, time + 60);
	line->profane = false;
	fifo.push_back(line);
}

} // namespace RBX
