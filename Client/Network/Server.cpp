#include "network/Server.h"

#include "PacketIds.h"
#include "network/API.h"
#include "network/NetworkSettings.h"
#include "network/Player.h"
#include "network/Players.h"
#ifndef __EMSCRIPTEN__
#include "network/WebSocketRelay.h"
#endif
#include "util/standardout.h"

#include <G3D/format.h>
#include <algorithm>
#include <stdexcept>

namespace RBX::Network {

char sServer[] = "NetworkServer";

static Reflection::BoundFuncDesc<Server, void(int, int), 2> server_startFunction(
	&Server::start, "Start", "port", "threadSleepTime", 30, Reflection::FunctionDescriptor::NeedTrustedCaller
);

static Reflection::BoundFuncDesc<Server, void(int), 1> f_disconnect(
	&Server::stop, "Stop", "blockDuration", 1000, Reflection::FunctionDescriptor::NeedTrustedCaller
);

static Reflection::BoundFuncDesc<Server, int(), 0> f_GetClientCount(
	&Server::getClientCount, "GetClientCount", Reflection::FunctionDescriptor::NeedTrustedCaller
);

Reflection::SignalDesc<Server, void(std::string, std::shared_ptr<Instance>)> Server::event_IncommingConnection(
	"IncommingConnection", "peer", "replicator", Reflection::FunctionDescriptor::NeedTrustedCaller
);

void Server::ClientProxy::onSentMarker(long id)
{
	sendPhysicsEnabled = true;
}

static bool isReplicator(std::shared_ptr<Instance> instance)
{
	return dynamic_cast<Replicator*>(instance.get()) != nullptr;
}

void Server::stop(int blockDuration)
{
#ifndef __EMSCRIPTEN__
	webSocketRelay.reset();
#endif

	if (transport->isActive()) {
		transport->shutdown(blockDuration);
	}

	removeAllChildren();
}

Server::ClientProxy::~ClientProxy() = default;

Server::~Server() = default;

void Server::start(int port, int threadSleepTime)
{
	if (!transport->startup(32, threadSleepTime, static_cast<unsigned short>(port))) {
		throw std::runtime_error("Failed to start network server");
	}

#ifndef __EMSCRIPTEN__
	webSocketRelay.reset(new WebSocketRelay(static_cast<unsigned short>(port), 32));
	if (!webSocketRelay->isActive()) {
		StandardOut::singleton()->print(MESSAGE_WARNING, "Failed to start WebSocket listener on port %d", port);
	}
#endif

	outgoingPort = port;
	StandardOut::singleton()->print(MESSAGE_INFO, "Starting network server on port %d", port);

	StandardOut::singleton()->print(MESSAGE_INFO, "IP addresses:");
	for (const std::string& address : transport->getLocalAddresses()) {
		StandardOut::singleton()->print(MESSAGE_INFO, "%s", address.c_str());
	}

	updateNetworkSimulator();
}

Server::ClientProxy::ClientProxy(Address systemAddress, Server* server)
	: Replicator(systemAddress, server->peerInterface()), server(server)
{
	setName(sReplicator);
}

void Server::ClientProxy::sendTop()
{
	BitStream bitStream;
	bitStream << (unsigned char) ID_SET_GLOBALS;

	bitStream << Guid::getLocalScope().toString();

	TopReplConts::iterator end = topReplicationContainers.end();
	for (TopReplConts::iterator iter = topReplicationContainers.begin(); iter != end; ++iter) {
		serializeId(bitStream, *iter);
	}

	writeProperties(topReplicationContainers[0], bitStream);

	peer->send(bitStream, MEDIUM_PRIORITY, RELIABLE_ORDERED, 0, remotePlayerId, false);
}

int Server::getClientCount()
{
	if (getChildren()) {
		return std::count_if(getChildren()->begin(), getChildren()->end(), isReplicator);
	}

	return 0;
}

PluginReceiveResult Server::ClientProxy::onReceive(Transport* peer, Packet* packet)
{
	const Address& systemAddress = packet->systemAddress;
	if (systemAddress != remotePlayerId) {
		return Replicator::onReceive(peer, packet);
	}

	switch (packet->data[0]) {
	case ID_REQUEST_CHARACTER:
		try {
			BitStream inBitstream(packet->data.data(), packet->data.size());
			inBitstream.ignoreBits(8);

			Instance* instance;
			Guid::Data id;
			if (deserializeInstanceRef(inBitstream, instance, id)) {
				if (NetworkSettings::singleton().printInstances) {
					StandardOut::singleton()->print(
						MESSAGE_INFO,
						"Received remotePlayer %s from %s",
						this,
						id.readableString(4).c_str(),
						systemAddress.toString().c_str()
					);
				}

				remotePlayer = shared_from_dynamic_cast<Player>(instance);

				if (!remotePlayer) {
					throw std::runtime_error("remotePlayer is NULL");
				}

				remotePlayer->loadCharacter();
			}
			else {
				throw std::runtime_error(
					G3D::format(
						"Couldn't resolve remotePlayer %s from %s",
						id.readableString(4).c_str(),
						systemAddress.toString().c_str()
					)
				);
			}
		}
		catch (std::exception& e) {
			StandardOut::singleton()->print(
				MESSAGE_ERROR, "Replicator::ClientProxy::OnReceive packet %d: %s", packet->data[0], e.what()
			);
		}
		return RR_STOP_PROCESSING_AND_DEALLOCATE;

	default:
		return Replicator::onReceive(peer, packet);
	}
}

bool Server::serverIsPresent(const Instance* context, bool testInDatamodel)
{
	const ServiceProvider* serviceProvider = ServiceProvider::findServiceProvider(context);
	return (serviceProvider ? serviceProvider->find<Server>() : nullptr) != nullptr;
}

void Server::onServiceProvider(const ServiceProvider* oldProvider, const ServiceProvider* newProvider)
{
	if (oldProvider) {
		players->setConnection(nullptr);
		stop(1000);
		players.reset();
	}

	Peer::onServiceProvider(oldProvider, newProvider);

	if (newProvider) {
		players = shared_from(newProvider->create<Players>());
		players->setConnection(peerInterface());
	}
}

Server::Server() : outgoingPort(0)
{
	setName(sServer);

	transport->setMaximumIncomingConnections(32);
	transport->setIncomingPassword(API::version);

	updateLogger();
}

PluginReceiveResult Server::onReceive(Transport* peer, Packet* packet)
{
	PluginReceiveResult result = Peer::onReceive(peer, packet);
	if (result != RR_CONTINUE_PROCESSING) {
		return result;
	}

	switch (packet->data[0]) {
	case ID_NEW_INCOMING_CONNECTION:
		try {
			StandardOut::singleton()->print(
				MESSAGE_INFO, "New connection from %s\n", packet->systemAddress.toString().c_str()
			);

			std::shared_ptr<ClientProxy> proxy = Creatable<Instance>::create<ClientProxy>(packet->systemAddress, this);
			proxy->setParent(this);
			proxy->sendTop();

			event_IncommingConnection.fire(this, packet->systemAddress.toString(), proxy);
		}
		catch (std::exception& e) {
			StandardOut::singleton()->print(
				MESSAGE_ERROR, "Server::OnReceive packet %d: %s", packet->data[0], e.what()
			);
		}
		break;
	}

	return RR_CONTINUE_PROCESSING;
}

} // namespace RBX::Network
