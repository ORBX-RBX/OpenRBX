#include "network/Transport.h"

#include "network/BitStream.h"

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <enet/enet.h>

#ifdef _WIN32
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <netdb.h>
#include <unistd.h>
#endif

namespace RBX::Network {

namespace {

const unsigned char orderedChannelCount = 32;
const unsigned char systemChannel = orderedChannelCount;
const std::size_t channelCount = orderedChannelCount + 1;

const std::uint32_t udpHeaderSize = 28;
const std::uint32_t defaultMTUSize = 1492;
const std::uint32_t connectionTimeout = 10000;
const std::uint32_t handshakeTimeout = 10000;
const std::uint32_t connectionRequestTimeout = 6000;
const std::uint32_t pingInterval = 5000;
const std::int64_t throughputCapBurst = 30000;
const std::uint32_t bandwidthExceededTime = 1000;
const std::size_t maximumHeldPackets = 1024;

enum DisconnectReason : std::uint32_t
{
	REASON_TIMEOUT,
	REASON_NOTIFICATION,
	REASON_INVALID_PASSWORD,
	REASON_NO_FREE_INCOMING_CONNECTIONS
};

bool initializeENet()
{
	static const bool initialized = [] {
		if (enet_initialize() != 0) {
			return false;
		}
		std::atexit(enet_deinitialize);
		return true;
	}();
	return initialized;
}

bool reached(std::uint32_t now, std::uint32_t time)
{
	return static_cast<std::int32_t>(now - time) >= 0;
}

void releasePacket(ENetPacket* packet)
{
	if (--packet->referenceCount == 0) {
		enet_packet_destroy(packet);
	}
}

void countUnsent(ENetPeer* peer, unsigned int (&counts)[NUMBER_OF_PRIORITIES])
{
	ENetList* lists[] = {&peer->outgoingCommands, &peer->outgoingSendReliableCommands};
	for (ENetList* list : lists) {
		for (ENetListIterator iter = enet_list_begin(list); iter != enet_list_end(list); iter = enet_list_next(iter)) {
			ENetOutgoingCommand* command = reinterpret_cast<ENetOutgoingCommand*>(iter);
			if (command->packet && command->packet->userData && command->fragmentOffset == 0) {
				++counts[reinterpret_cast<std::intptr_t>(command->packet->userData) - 1];
			}
		}
	}
}

} // namespace

const char* messageIdToString(unsigned char id)
{
	switch (id) {
	case ID_INTERNAL_PING:
		return "ID_INTERNAL_PING";
	case ID_CONNECTED_PONG:
		return "ID_CONNECTED_PONG";
	case ID_CONNECTION_REQUEST:
		return "ID_CONNECTION_REQUEST";
	case ID_CONNECTION_REQUEST_ACCEPTED:
		return "ID_CONNECTION_REQUEST_ACCEPTED";
	case ID_CONNECTION_ATTEMPT_FAILED:
		return "ID_CONNECTION_ATTEMPT_FAILED";
	case ID_NEW_INCOMING_CONNECTION:
		return "ID_NEW_INCOMING_CONNECTION";
	case ID_NO_FREE_INCOMING_CONNECTIONS:
		return "ID_NO_FREE_INCOMING_CONNECTIONS";
	case ID_DISCONNECTION_NOTIFICATION:
		return "ID_DISCONNECTION_NOTIFICATION";
	case ID_CONNECTION_LOST:
		return "ID_CONNECTION_LOST";
	case ID_INVALID_PASSWORD:
		return "ID_INVALID_PASSWORD";
	case ID_TIMESTAMP:
		return "ID_TIMESTAMP";
	default:
		return "Unknown";
	}
}

std::uint32_t getTime()
{
	static const std::chrono::steady_clock::time_point start = std::chrono::steady_clock::now();
	return static_cast<std::uint32_t>(
		std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count()
	);
}

std::string Address::toString() const
{
	const unsigned char* bytes = reinterpret_cast<const unsigned char*>(&host);
	return std::to_string(bytes[0]) + "." + std::to_string(bytes[1]) + "." + std::to_string(bytes[2]) + "." +
		   std::to_string(bytes[3]) + ":" + std::to_string(port);
}

Transport::Transport()
	: stopThread(false), threadSleepTime(0), host(nullptr), maximumIncomingConnections(0), maxSendBPS(0),
	  minExtraPing(0), extraPingVariance(0)
{
}

Transport::~Transport()
{
	shutdown(0);
}

bool Transport::startup(unsigned int maxConnections, int threadSleepTime, unsigned short port)
{
	if (!initializeENet() || host) {
		return false;
	}

#ifdef __EMSCRIPTEN__
	host = enet_host_create(nullptr, maxConnections + 1, channelCount, 0, 0);
#else
	ENetAddress address;
	address.host = ENET_HOST_ANY;
	address.port = port;

	host = enet_host_create(&address, maxConnections + 1, channelCount, 0, 0);
#endif
	if (!host) {
		return false;
	}

	host->mtu = defaultMTUSize - udpHeaderSize;

	connections = std::vector<Connection>(host->peerCount);
	publishedStatistics.assign(host->peerCount, Statistics());
	outgoing.clear();
	delayed.clear();
	incoming.clear();

	this->threadSleepTime = threadSleepTime;
	stopThread = false;
	thread = std::thread(&Transport::run, this);

	return true;
}

void Transport::stop()
{
	{
		std::lock_guard<std::mutex> lock(mutex);
		stopThread = true;
	}
	wakeThread.notify_all();
	thread.join();
}

void Transport::shutdown(unsigned int blockDuration)
{
	if (!host) {
		return;
	}

	stop();

	if (blockDuration > 0) {
		std::uint32_t now = getTime();
		processOutgoing(now);
		while (!delayed.empty()) {
			route(delayed.front());
			delayed.pop_front();
		}

		for (Connection& connection : connections) {
			if (connection.state == State::Connected || connection.closing) {
				pump(connection, now, true);
				disconnect(connection, REASON_NOTIFICATION, true);
			}
			else if (connection.state == State::Connecting || connection.state == State::Pending) {
				disconnect(connection, REASON_NOTIFICATION, false);
			}
		}

		std::uint32_t deadline = now + blockDuration;
		while (!reached(getTime(), deadline)) {
			bool anyActive = false;
			for (std::size_t i = 0; i < host->peerCount; ++i) {
				if (host->peers[i].state != ENET_PEER_STATE_DISCONNECTED) {
					anyActive = true;
				}
			}
			if (!anyActive) {
				break;
			}

			ENetEvent event;
			while (enet_host_service(host, &event, 15) > 0) {
				if (event.type == ENET_EVENT_TYPE_RECEIVE) {
					enet_packet_destroy(event.packet);
				}
			}
		}
	}

	enet_host_destroy(host);
	host = nullptr;

	for (std::deque<OutgoingMessage>* queue : {&outgoing, &delayed}) {
		for (OutgoingMessage& message : *queue) {
			if (message.packet && message.packet->referenceCount == 0) {
				enet_packet_destroy(message.packet);
			}
		}
		queue->clear();
	}

	for (Connection& connection : connections) {
		resetConnection(connection);
	}
	incoming.clear();
}

bool Transport::isActive() const
{
	return host != nullptr;
}

bool Transport::connect(const char* hostName, unsigned short port, const std::string& password)
{
	if (!host) {
		return false;
	}

	ENetAddress address;
	if (enet_address_set_host(&address, hostName) != 0) {
		return false;
	}
	address.port = port;

	std::lock_guard<std::mutex> lock(mutex);

	for (const Connection& connection : connections) {
		if (connection.state != State::Free && connection.address == Address{address.host, address.port}) {
			return false;
		}
	}

	ENetPeer* peer = enet_host_connect(host, &address, channelCount, 0);
	if (!peer) {
		return false;
	}

	enet_peer_timeout(peer, 0, connectionTimeout, connectionTimeout);

	Connection& connection = connectionFor(peer);
	resetConnection(connection);
	connection.state = State::Connecting;
	connection.peer = peer;
	connection.address = Address{address.host, address.port};
	connection.stateTime = getTime();

	outgoingPassword = password;

	return true;
}

void Transport::closeConnection(const Address& address)
{
	OutgoingMessage message;
	message.address = address;
	message.close = true;
	enqueue(message);
}

void Transport::setMaximumIncomingConnections(unsigned int count)
{
	std::lock_guard<std::mutex> lock(mutex);
	maximumIncomingConnections = count;
}

void Transport::setIncomingPassword(const std::string& password)
{
	std::lock_guard<std::mutex> lock(mutex);
	incomingPassword = password;
}

std::vector<std::string> Transport::getLocalAddresses() const
{
	std::vector<std::string> result;
	if (!initializeENet()) {
		return result;
	}

	char hostName[256];
	if (gethostname(hostName, sizeof(hostName)) != 0) {
		return result;
	}
	hostName[sizeof(hostName) - 1] = '\0';

	addrinfo hints = {};
	hints.ai_family = AF_INET;
	hints.ai_socktype = SOCK_DGRAM;
	addrinfo* list = nullptr;
	if (getaddrinfo(hostName, nullptr, &hints, &list) != 0) {
		return result;
	}

	for (addrinfo* info = list; info; info = info->ai_next) {
		char text[INET_ADDRSTRLEN];
		if (inet_ntop(AF_INET, &reinterpret_cast<const sockaddr_in*>(info->ai_addr)->sin_addr, text, sizeof(text))) {
			result.push_back(text);
		}
	}

	freeaddrinfo(list);
	return result;
}

void Transport::send(
	const BitStream& stream,
	PacketPriority priority,
	PacketReliability reliability,
	unsigned char orderingChannel,
	const Address& address,
	bool broadcast
)
{
	send(stream.getData(), stream.getNumberOfBytesUsed(), priority, reliability, orderingChannel, address, broadcast);
}

void Transport::send(
	const unsigned char* data,
	std::size_t length,
	PacketPriority priority,
	PacketReliability reliability,
	unsigned char orderingChannel,
	const Address& address,
	bool broadcast
)
{
	if (!host || length == 0 || orderingChannel >= orderedChannelCount) {
		return;
	}

	for (std::size_t i = 0; i < plugins.size(); ++i) {
		plugins[i]->onDirectSend(data, length, address);
	}

	OutgoingMessage message;
	message.priority = priority;
	message.address = address;
	message.broadcast = broadcast;

	switch (reliability) {
	case UNRELIABLE:
		message.packet = enet_packet_create(data, length, ENET_PACKET_FLAG_UNSEQUENCED);
		message.channel = systemChannel;
		break;
	case RELIABLE:
		message.packet = enet_packet_create(data, length, ENET_PACKET_FLAG_RELIABLE);
		message.channel = systemChannel;
		break;
	case RELIABLE_ORDERED:
		message.packet = enet_packet_create(data, length, ENET_PACKET_FLAG_RELIABLE);
		message.channel = orderingChannel;
		break;
	}

	if (!message.packet) {
		return;
	}

	message.packet->userData = reinterpret_cast<void*>(static_cast<std::intptr_t>(priority) + 1);
	enqueue(message);
}

void Transport::enqueue(OutgoingMessage message)
{
	if (!host) {
		if (message.packet) {
			enet_packet_destroy(message.packet);
		}
		return;
	}

	std::lock_guard<std::mutex> lock(mutex);
	outgoing.push_back(message);
}

std::unique_ptr<Packet> Transport::receive()
{
	if (!host) {
		return nullptr;
	}

	for (std::size_t i = 0; i < plugins.size(); ++i) {
		plugins[i]->update(this);
	}

	while (true) {
		std::unique_ptr<Packet> packet;
		{
			std::lock_guard<std::mutex> lock(mutex);
			if (incoming.empty()) {
				return nullptr;
			}

			packet = std::move(incoming.front());
			incoming.pop_front();

			if (packet->data.size() >= 5 && packet->data[0] == ID_TIMESTAMP) {
				std::uint32_t clockDifferential = 0;
				if (const Connection* connection = findConnection(packet->systemAddress)) {
					int lowestPingSoFar = 65535;
					for (const PingSample& sample : connection->pings) {
						if (sample.pingTime == 65535) {
							break;
						}
						if (sample.pingTime < lowestPingSoFar) {
							clockDifferential = sample.clockDifferential;
							lowestPingSoFar = sample.pingTime;
						}
					}
				}

				unsigned char* bytes = packet->data.data() + 1;
				std::uint32_t timeStamp = (std::uint32_t(bytes[0]) << 24) | (std::uint32_t(bytes[1]) << 16) |
										  (std::uint32_t(bytes[2]) << 8) | std::uint32_t(bytes[3]);
				timeStamp -= clockDifferential;
				bytes[0] = static_cast<unsigned char>(timeStamp >> 24);
				bytes[1] = static_cast<unsigned char>(timeStamp >> 16);
				bytes[2] = static_cast<unsigned char>(timeStamp >> 8);
				bytes[3] = static_cast<unsigned char>(timeStamp);
			}
		}

		for (std::size_t i = 0; i < plugins.size(); ++i) {
			plugins[i]->onDirectReceive(packet->data.data(), packet->data.size(), packet->systemAddress);
		}

		bool consumed = false;
		for (std::size_t i = 0; i < plugins.size(); ++i) {
			if (plugins[i]->onReceive(this, packet.get()) == RR_STOP_PROCESSING_AND_DEALLOCATE) {
				consumed = true;
				break;
			}
		}

		if (!consumed) {
			return packet;
		}
	}
}

void Transport::attachPlugin(TransportPlugin* plugin)
{
	if (std::find(plugins.begin(), plugins.end(), plugin) == plugins.end()) {
		plugins.push_back(plugin);
	}
}

void Transport::detachPlugin(TransportPlugin* plugin)
{
	std::vector<TransportPlugin*>::iterator iter = std::find(plugins.begin(), plugins.end(), plugin);
	if (iter != plugins.end()) {
		plugins.erase(iter);
	}
}

const Statistics* Transport::getStatistics(const Address& address)
{
	std::lock_guard<std::mutex> lock(mutex);
	Connection* connection = findConnection(address);
	if (!connection) {
		return nullptr;
	}

	Statistics& published = publishedStatistics[connection - connections.data()];
	published = connection->statistics;
	return &published;
}

int Transport::getLastPing(const Address& address) const
{
	std::lock_guard<std::mutex> lock(mutex);
	const Connection* connection = findConnection(address);
	return connection ? static_cast<int>(connection->peer->lastRoundTripTime) : -1;
}

int Transport::getAveragePing(const Address& address) const
{
	std::lock_guard<std::mutex> lock(mutex);
	const Connection* connection = findConnection(address);
	if (!connection) {
		return -1;
	}

	int sum = 0;
	int quantity = 0;
	for (; quantity < pingSampleCount; ++quantity) {
		if (connection->pings[quantity].pingTime == 65535) {
			break;
		}
		sum += connection->pings[quantity].pingTime;
	}

	return quantity > 0 ? sum / quantity : -1;
}

int Transport::getLowestPing(const Address& address) const
{
	std::lock_guard<std::mutex> lock(mutex);
	const Connection* connection = findConnection(address);
	return connection ? connection->lowestPing : -1;
}

int Transport::getMTUSize(const Address& address) const
{
	std::lock_guard<std::mutex> lock(mutex);
	const Connection* connection = findConnection(address);
	return connection ? static_cast<int>(connection->peer->mtu + udpHeaderSize) : static_cast<int>(defaultMTUSize);
}

void Transport::applyNetworkSimulator(int maxSendBPS, int minExtraPing, int extraPingVariance)
{
	std::lock_guard<std::mutex> lock(mutex);
	this->maxSendBPS = (std::max) (maxSendBPS, 0);
	this->minExtraPing = (std::max) (minExtraPing, 0);
	this->extraPingVariance = (std::max) (extraPingVariance, 0);
}

Transport::Connection* Transport::findConnection(const Address& address)
{
	for (Connection& connection : connections) {
		if (connection.state == State::Connected && connection.address == address) {
			return &connection;
		}
	}
	return nullptr;
}

const Transport::Connection* Transport::findConnection(const Address& address) const
{
	for (const Connection& connection : connections) {
		if (connection.state == State::Connected && connection.address == address) {
			return &connection;
		}
	}
	return nullptr;
}

Transport::Connection& Transport::connectionFor(ENetPeer* peer)
{
	return connections[peer - host->peers];
}

unsigned int Transport::countConnected() const
{
	return static_cast<unsigned int>(std::count_if(connections.begin(), connections.end(), [](const Connection& c) {
		return c.state == State::Connected;
	}));
}

void Transport::run()
{
	std::unique_lock<std::mutex> lock(mutex);

	while (!stopThread) {
		std::uint32_t now = getTime();

		processOutgoing(now);

		ENetEvent event;
		while (enet_host_service(host, &event, 0) > 0) {
			switch (event.type) {
			case ENET_EVENT_TYPE_CONNECT:
				handleConnect(event.peer, now);
				break;
			case ENET_EVENT_TYPE_DISCONNECT:
				handleDisconnect(event.peer, event.data);
				break;
			case ENET_EVENT_TYPE_RECEIVE:
				handleReceive(event.peer, event.packet, now);
				break;
			default:
				break;
			}
		}

		sendPings(now);
		expireConnections(now);
		enet_host_flush(host);
		updateStatistics(now);

		wakeThread.wait_for(lock, std::chrono::milliseconds(threadSleepTime), [this] { return stopThread; });
	}
}

void Transport::processOutgoing(std::uint32_t now)
{
	bool simulateLag = minExtraPing > 0 || extraPingVariance > 0;

	while (!outgoing.empty()) {
		OutgoingMessage message = outgoing.front();
		outgoing.pop_front();

		if (simulateLag || !delayed.empty()) {
			message.releaseTime = now;
			if (simulateLag) {
				message.releaseTime += minExtraPing + (extraPingVariance > 0 ? random() % extraPingVariance : 0);
			}
			if (!delayed.empty() && !reached(message.releaseTime, delayed.back().releaseTime)) {
				message.releaseTime = delayed.back().releaseTime;
			}
			delayed.push_back(message);
		}
		else {
			route(message);
		}
	}

	while (!delayed.empty() && reached(now, delayed.front().releaseTime)) {
		route(delayed.front());
		delayed.pop_front();
	}

	for (Connection& connection : connections) {
		if (connection.state == State::Connected || connection.closing) {
			pump(connection, now, false);
		}
	}
}

void Transport::route(OutgoingMessage& message)
{
	if (message.close) {
		for (Connection& connection : connections) {
			if (connection.address != message.address) {
				continue;
			}

			if (connection.state == State::Connected) {
				connection.state = State::Disconnecting;
				connection.closing = true;
				connection.heldPackets.clear();
			}
			else if (connection.state == State::Connecting || connection.state == State::Pending) {
				disconnect(connection, REASON_NOTIFICATION, false);
			}
		}
		return;
	}

	for (Connection& connection : connections) {
		if (connection.state != State::Connected) {
			continue;
		}
		if (message.broadcast == (connection.address == message.address)) {
			continue;
		}

		++message.packet->referenceCount;
		connection.sendQueues[message.priority].push_back(QueuedMessage{message.packet, message.channel});
	}

	if (message.packet->referenceCount == 0) {
		enet_packet_destroy(message.packet);
	}
}

void Transport::pump(Connection& connection, std::uint32_t now, bool flushAll)
{
	std::uint32_t elapsed = now - connection.lastUpdateTime;
	connection.lastUpdateTime = now;

	if (!flushAll) {
		if (maxSendBPS > 0 && connection.throughputCapCountdown > 0) {
			connection.throughputCapCountdown -= static_cast<std::int64_t>(elapsed) * 1000;
			if (connection.throughputCapCountdown > 0) {
				return;
			}
			connection.throughputCapCountdown = 0;
		}

		unsigned int unsent[NUMBER_OF_PRIORITIES] = {};
		countUnsent(connection.peer, unsent);
		for (unsigned int count : unsent) {
			if (count > 0) {
				return;
			}
		}
	}

	for (std::deque<QueuedMessage>& queue : connection.sendQueues) {
		while (!queue.empty()) {
			QueuedMessage message = queue.front();
			queue.pop_front();

			if (enet_peer_send(connection.peer, message.channel, message.packet) == 0) {
				connection.bytesSent += message.packet->dataLength;
			}

			std::size_t length = message.packet->dataLength;
			releasePacket(message.packet);

			if (!flushAll && maxSendBPS > 0) {
				connection.throughputCapCountdown += static_cast<std::int64_t>(length * 8 * 1000000.0 / maxSendBPS);
				if (connection.throughputCapCountdown > throughputCapBurst) {
					return;
				}
			}
		}
	}

	if (connection.closing && !flushAll) {
		connection.closing = false;
		disconnect(connection, REASON_NOTIFICATION, true);
	}
}

void Transport::handleConnect(ENetPeer* peer, std::uint32_t now)
{
	Connection& connection = connectionFor(peer);

	if (connection.state == State::Connecting) {
		connection.transportConnected = true;
		connection.stateTime = now;

		BitStream request;
		request.write(static_cast<unsigned char>(ID_CONNECTION_REQUEST));
		for (char c : outgoingPassword) {
			request.write(static_cast<unsigned char>(c));
		}
		sendSystemMessage(connection, request, true);
		return;
	}

	enet_peer_timeout(peer, 0, connectionTimeout, connectionTimeout);

	resetConnection(connection);
	connection.state = State::Pending;
	connection.peer = peer;
	connection.address = Address{peer->address.host, peer->address.port};
	connection.stateTime = now;
}

void Transport::handleDisconnect(ENetPeer* peer, std::uint32_t reason)
{
	Connection& connection = connectionFor(peer);

	switch (connection.state) {
	case State::Connected:
		pushIncoming(connection, reason == REASON_TIMEOUT ? ID_CONNECTION_LOST : ID_DISCONNECTION_NOTIFICATION);
		break;
	case State::Connecting:
		if (reason == REASON_INVALID_PASSWORD) {
			pushIncoming(connection, ID_INVALID_PASSWORD);
		}
		else if (reason == REASON_NO_FREE_INCOMING_CONNECTIONS) {
			pushIncoming(connection, ID_NO_FREE_INCOMING_CONNECTIONS);
		}
		else {
			pushIncoming(connection, ID_CONNECTION_ATTEMPT_FAILED);
		}
		break;
	default:
		break;
	}

	resetConnection(connection);
}

void Transport::handleReceive(ENetPeer* peer, ENetPacket* enetPacket, std::uint32_t now)
{
	Connection& connection = connectionFor(peer);

	if (enetPacket->dataLength > 0) {
		if (enetPacket->data[0] < ID_TIMESTAMP) {
			handleSystemMessage(connection, enetPacket->data, enetPacket->dataLength, now);
		}
		else if (
			connection.state == State::Connected ||
			(connection.state == State::Connecting && connection.heldPackets.size() < maximumHeldPackets)
		) {
			std::unique_ptr<Packet> packet(new Packet());
			packet->systemAddress = connection.address;
			packet->data.assign(enetPacket->data, enetPacket->data + enetPacket->dataLength);

			if (connection.state == State::Connected) {
				incoming.push_back(std::move(packet));
			}
			else {
				connection.heldPackets.push_back(std::move(packet));
			}
		}
	}

	enet_packet_destroy(enetPacket);
}

void Transport::handleSystemMessage(
	Connection& connection, const unsigned char* data, std::size_t length, std::uint32_t now
)
{
	BitStream stream(data, length);
	stream.ignoreBits(8);

	switch (data[0]) {
	case ID_INTERNAL_PING:
		if (connection.state == State::Connected && length == 1 + sizeof(std::uint32_t)) {
			std::uint32_t sendPingTime;
			stream.read(sendPingTime);

			BitStream reply;
			reply.write(static_cast<unsigned char>(ID_CONNECTED_PONG));
			reply.write(sendPingTime);
			reply.write(getTime());
			sendSystemMessage(connection, reply, false);
		}
		break;

	case ID_CONNECTED_PONG:
		if (connection.state == State::Connected && length == 1 + 2 * sizeof(std::uint32_t)) {
			std::uint32_t sendPingTime;
			std::uint32_t sendPongTime;
			stream.read(sendPingTime);
			stream.read(sendPongTime);

			std::uint32_t time = getTime();
			int ping = reached(time, sendPingTime) ? static_cast<int>(time - sendPingTime) : 0;
			PingSample& sample = connection.pings[connection.pingWriteIndex];
			int lastPing = sample.pingTime;

			if (lastPing <= 0 || (ping < lastPing * 3 && ping < 1200)) {
				sample.pingTime = static_cast<unsigned short>(ping);
				sample.clockDifferential = sendPongTime - time / 2 - sendPingTime / 2;

				if (connection.lowestPing > ping) {
					connection.lowestPing = ping;
				}

				connection.pingWriteIndex = (connection.pingWriteIndex + 1) % pingSampleCount;
			}
		}
		break;

	case ID_CONNECTION_REQUEST:
		if (connection.state == State::Pending) {
			std::string password(data + 1, data + length);
			if (password != incomingPassword) {
				disconnect(connection, REASON_INVALID_PASSWORD, false);
			}
			else if (countConnected() >= maximumIncomingConnections) {
				disconnect(connection, REASON_NO_FREE_INCOMING_CONNECTIONS, false);
			}
			else {
				accept(connection, now);

				BitStream reply;
				reply.write(static_cast<unsigned char>(ID_CONNECTION_REQUEST_ACCEPTED));
				sendSystemMessage(connection, reply, true);

				pushIncoming(connection, ID_NEW_INCOMING_CONNECTION);
			}
		}
		break;

	case ID_CONNECTION_REQUEST_ACCEPTED:
		if (connection.state == State::Connecting) {
			accept(connection, now);
			pushIncoming(connection, ID_CONNECTION_REQUEST_ACCEPTED);

			for (std::unique_ptr<Packet>& packet : connection.heldPackets) {
				incoming.push_back(std::move(packet));
			}
			connection.heldPackets.clear();
		}
		break;

	default:
		break;
	}
}

void Transport::accept(Connection& connection, std::uint32_t now)
{
	connection.state = State::Connected;
	connection.nextPingTime = now;
	connection.lastUpdateTime = now;
	connection.bandwidthWindowStart = now;
	connection.backlogStart = now;
}

void Transport::disconnect(Connection& connection, std::uint32_t reason, bool later)
{
	if (later) {
		enet_peer_disconnect_later(connection.peer, reason);
	}
	else {
		enet_peer_disconnect(connection.peer, reason);
	}

	if (connection.peer->state == ENET_PEER_STATE_DISCONNECTED) {
		resetConnection(connection);
	}
	else {
		connection.state = State::Disconnecting;
		connection.heldPackets.clear();
	}
}

void Transport::resetConnection(Connection& connection)
{
	for (std::deque<QueuedMessage>& queue : connection.sendQueues) {
		for (QueuedMessage& message : queue) {
			releasePacket(message.packet);
		}
	}

	connection = Connection();
}

void Transport::pushIncoming(Connection& connection, unsigned char id)
{
	std::unique_ptr<Packet> packet(new Packet());
	packet->systemAddress = connection.address;
	packet->data.push_back(id);
	incoming.push_back(std::move(packet));
}

void Transport::sendSystemMessage(Connection& connection, const BitStream& stream, bool reliable)
{
	ENetPacket* packet = enet_packet_create(
		stream.getData(),
		stream.getNumberOfBytesUsed(),
		reliable ? ENET_PACKET_FLAG_RELIABLE : ENET_PACKET_FLAG_UNSEQUENCED
	);
	if (packet && enet_peer_send(connection.peer, systemChannel, packet) != 0) {
		enet_packet_destroy(packet);
	}
}

void Transport::sendPings(std::uint32_t now)
{
	for (Connection& connection : connections) {
		if (connection.state == State::Connected && reached(now, connection.nextPingTime)) {
			BitStream ping;
			ping.write(static_cast<unsigned char>(ID_INTERNAL_PING));
			ping.write(getTime());
			sendSystemMessage(connection, ping, false);

			connection.nextPingTime = now + pingInterval;
		}
	}
}

void Transport::expireConnections(std::uint32_t now)
{
	for (Connection& connection : connections) {
		if (connection.state == State::Pending) {
			if (reached(now, connection.stateTime + handshakeTimeout)) {
				disconnect(connection, REASON_NOTIFICATION, false);
			}
		}
		else if (connection.state == State::Connecting) {
			std::uint32_t timeout = connection.transportConnected ? handshakeTimeout : connectionRequestTimeout;
			if (reached(now, connection.stateTime + timeout)) {
				pushIncoming(connection, ID_CONNECTION_ATTEMPT_FAILED);
				disconnect(connection, REASON_NOTIFICATION, false);
			}
		}
		else if (connection.state == State::Connected || connection.state == State::Disconnecting) {
			ENetPeer* peer = connection.peer;
			if (peer->lastReceiveTime != 0 && reached(host->serviceTime, peer->lastReceiveTime + connectionTimeout)) {
				if (connection.state == State::Connected) {
					pushIncoming(connection, ID_CONNECTION_LOST);
				}
				enet_peer_reset(peer);
				resetConnection(connection);
			}
		}
	}
}

void Transport::updateStatistics(std::uint32_t now)
{
	for (Connection& connection : connections) {
		if (connection.state != State::Connected) {
			continue;
		}

		Statistics& statistics = connection.statistics;
		for (int priority = 0; priority < NUMBER_OF_PRIORITIES; ++priority) {
			statistics.messageSendBuffer[priority] = static_cast<unsigned int>(connection.sendQueues[priority].size());
		}
		countUnsent(connection.peer, statistics.messageSendBuffer);

		bool backlogged = false;
		for (unsigned int count : statistics.messageSendBuffer) {
			backlogged = backlogged || count > 0;
		}

		if (!backlogged) {
			connection.backlogStart = now;
		}
		statistics.bandwidthExceeded = backlogged && now - connection.backlogStart > bandwidthExceededTime;

		std::uint32_t elapsed = now - connection.bandwidthWindowStart;
		if (elapsed >= 1000) {
			statistics.bitsPerSecond = static_cast<double>(connection.bytesSent) * 8.0 * 1000.0 / elapsed;
			connection.bytesSent = 0;
			connection.bandwidthWindowStart = now;
		}

		statistics.packetLoss =
			static_cast<float>(connection.peer->packetLoss) / static_cast<float>(ENET_PEER_PACKET_LOSS_SCALE);
	}
}

} // namespace RBX::Network
