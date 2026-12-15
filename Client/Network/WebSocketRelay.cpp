#include "network/WebSocketRelay.h"

#include <enet/enet.h>
#include <httplib.h>
#include <string>

namespace RBX::Network {

namespace {

const int readTimeout = 1;
const int idleTimeout = 10;
const enet_uint32 waitTimeout = 100;

void relay(httplib::ws::WebSocket& client, unsigned short port, const std::atomic<bool>& stopping)
{
	ENetAddress address;
	enet_address_set_host_ip(&address, "127.0.0.1");
	address.port = port;

	ENetSocket socket = enet_socket_create(ENET_SOCKET_TYPE_DATAGRAM);
	if (socket == ENET_SOCKET_NULL) {
		return;
	}
	if (enet_socket_connect(socket, &address) != 0 || enet_socket_set_option(socket, ENET_SOCKOPT_NONBLOCK, 1) != 0) {
		enet_socket_destroy(socket);
		return;
	}

	std::atomic<bool> done(false);
	std::thread outbound([&client, socket, &done] {
		char data[ENET_PROTOCOL_MAXIMUM_MTU];
		ENetBuffer buffer;
		buffer.data = data;
		buffer.dataLength = sizeof(data);

		while (!done) {
			enet_uint32 condition = ENET_SOCKET_WAIT_RECEIVE | ENET_SOCKET_WAIT_INTERRUPT;
			if (enet_socket_wait(socket, &condition, waitTimeout) != 0) {
				break;
			}
			if (!(condition & ENET_SOCKET_WAIT_RECEIVE)) {
				continue;
			}

			int length = enet_socket_receive(socket, nullptr, &buffer, 1);
			if (length < 0 || (length > 0 && !client.send(data, static_cast<std::size_t>(length)))) {
				break;
			}
		}
		done = true;
	});

	client.set_read_timeout(readTimeout);

	std::string message;
	int idle = 0;
	while (!done && !stopping) {
		httplib::ws::ReadResult result = client.read(message);
		if (result == httplib::ws::Timeout) {
			if (++idle == idleTimeout) {
				break;
			}
			continue;
		}
		if (result != httplib::ws::Binary || message.size() > ENET_PROTOCOL_MAXIMUM_MTU) {
			break;
		}
		idle = 0;

		ENetBuffer buffer;
		buffer.data = message.data();
		buffer.dataLength = message.size();
		if (enet_socket_send(socket, nullptr, &buffer, 1) < 0) {
			break;
		}
	}

	done = true;
	outbound.join();
	enet_socket_destroy(socket);
}

} // namespace

WebSocketRelay::WebSocketRelay(unsigned short port, unsigned int maxConnections)
	: server(new httplib::Server), stopping(false)
{
	server->new_task_queue = [maxConnections] { return new httplib::ThreadPool(1, maxConnections, maxConnections); };
	server->WebSocket("/", [this, port](const httplib::Request&, httplib::ws::WebSocket& client) {
		relay(client, port, stopping);
	});

	if (!server->bind_to_port("0.0.0.0", port)) {
		server.reset();
		return;
	}

	thread = std::thread([this] { server->listen_after_bind(); });
	server->wait_until_ready();
}

WebSocketRelay::~WebSocketRelay()
{
	if (!server) {
		return;
	}

	stopping = true;
	server->stop();
	thread.join();
}

bool WebSocketRelay::isActive() const
{
	return server != nullptr;
}

} // namespace RBX::Network
