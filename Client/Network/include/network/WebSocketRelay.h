#ifndef NETWORK_WEBSOCKETRELAY_H
#define NETWORK_WEBSOCKETRELAY_H

#include <atomic>
#include <memory>
#include <thread>

namespace httplib {

class Server;

} // namespace httplib

namespace RBX::Network {

class WebSocketRelay
{
public:
	WebSocketRelay(unsigned short port, unsigned int maxConnections);
	WebSocketRelay(const WebSocketRelay&) = delete;
	WebSocketRelay& operator=(const WebSocketRelay&) = delete;
	~WebSocketRelay();

	bool isActive() const;

private:
	std::unique_ptr<httplib::Server> server;
	std::atomic<bool> stopping;
	std::thread thread;
};

} // namespace RBX::Network

#endif // NETWORK_WEBSOCKETRELAY_H
