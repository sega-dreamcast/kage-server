/*
	Kage game server.
	Copyright 2019 Shuouma <dreamcast-talk.com>
    Copyright 2025 Flyinghead <flyinghead.github@gmail.com>

    This program is free software: you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation, either version 3 of the License, or
    (at your option) any later version.

    This program is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
    GNU General Public License for more details.

    You should have received a copy of the GNU General Public License
    along with this program.  If not, see <https://www.gnu.org/licenses/>.
*/
#pragma once
#include "kage.h"
#include "asio.h"
#include <stdint.h>
#include <string>
#include <array>
#include <deque>
#include <map>
#include <memory>
#include <random>
#include <set>
#include <chrono>
extern "C" {
#include "blowfish.h"
}

class Player;
class Room;
class Lobby;
class LobbyServer;
class Packet;

using Clock = std::chrono::steady_clock;
using time_point = std::chrono::time_point<Clock>;

class Player
{
public:
	Player(LobbyServer& server, const asio::ip::udp::endpoint& endpoint, uint32_t id, asio::io_context& io_context)
		: server(server), id(id), endpoint(endpoint), timer(io_context)
	{
		setAlive();
	}

	uint32_t getId() const {
		return id;
	}

	const std::string& getName() const {
		return name;
	}
	void setName(const std::string& name) {
		this->name = name;
	}
	const asio::ip::udp::endpoint& getEndpoint() const {
		return endpoint;
	}

	void setStatus(uint32_t status) {
		this->status = status;
	}

	Lobby *getLobby() const {
		return lobby;
	}
	void setLobby(Lobby *lobby) {
		this->lobby = lobby;
	}

	Room *getRoom() const {
		return room;
	}
	void setRoom(Room *room) {
		this->room = room;
	}

	void send(Packet& packet);
	static void sendToAll(Packet& packet, const std::vector<Player *>& players, Player *except = nullptr);

	uint32_t getUnrelSeqAndInc() {
		return unrelSeq++;
	}
	uint32_t getUnrelSeq() const {
		return unrelSeq;
	}
	// The game ignores numbers below the last it got, also from a new server
	void setUnrelSeq(uint32_t seq) {
		unrelSeq = seq;
	}

	// Send nothing unasked after this: the game doesn't check which server it is from
	void setHandedOver() {
		handedOver = true;
	}
	bool isHandedOver() const {
		return handedOver;
	}

	void notifyRoomOnAck() {
		waitingForSeq = relSeq;
	}
	void ackRUdp(uint32_t seq);

	void setAlive();
	bool timedOut() const;

	time_point getLastTimeSeen() const {
		return lastTime;
	}

private:
	void sendRel(Packet& packet, uint32_t seq);
	void resendTimer(const std::error_code& ec);

	LobbyServer& server;
	uint32_t id = 0;
	std::string name;
	asio::ip::udp::endpoint endpoint;

	uint32_t status = 0;
	Lobby *lobby = nullptr;
	Room *room = nullptr;
	uint32_t relSeq = 0; // must start at 0
	int ackedRelSeq = -1;
	uint32_t unrelSeq = 0;
	int waitingForSeq = -1;
	time_point lastTime;
	Packet lastRelPacket;
	std::deque<std::pair<uint32_t, Packet>> relQueue;
	asio::steady_timer timer;
	int sendCount = 0;
	bool handedOver = false;
};

class Room
{
public:
	static constexpr uint32_t SERVER_READY = 0x00000001;
	static constexpr uint32_t PASSSWORD = 0x01000000;
	static constexpr uint32_t TEAM = 0x02000000;
	// 04000000: can start?
	static constexpr uint32_t LOCKED = 0x40000000;
	static constexpr uint32_t PLAYING = 0x80000000;

	Room(Lobby& lobby, uint32_t id, const std::string& name, uint32_t attributes, Player *owner, asio::io_context& io_context);
	~Room();

	uint32_t getId() const {
		return id;
	}
	const std::string& getName() const {
		return name;
	}
	Player *getOwner() const {
		return owner;
	}

	uint32_t getAttributes() const {
		return attributes;
	}
	void setAttributes(uint32_t attributes);

	uint32_t getMaxPlayers() const {
		return maxPlayers;
	}
	void setMaxPlayers(uint32_t maxPlayers) {
		this->maxPlayers = maxPlayers;
	}

	const std::string& getPassword() const {
		return password;
	}
	void setPassword(const std::string& password) {
		this->password = password;
	}

	uint32_t getPlayerCount() const {
		return (uint32_t)players.size();
	}
	int getPlayerIndex(const Player *player);

	void addPlayer(Player *player);
	bool removePlayer(Player *player);

	const std::vector<Player *>& getPlayers() const {
		return players;
	}

	using sysdata_t = std::array<uint8_t, 20>;
	std::vector<sysdata_t> getSysData() const;
	void setSysData(const Player *player, const sysdata_t& sysdata);

	void setGameData(const Player *player, const uint8_t *data);

	using result_t = std::array<uint8_t, 32>;
	std::vector<result_t> getResults() const;
	bool setResult(const Player *player, const uint8_t *result);

	bool setReady(const Player *player);

	uint16_t getNextFrame() {
		return frameNum++;
	}

	void reset();
	void startSync();
	void endGame();

	void rudpAcked(Player *player);

	void writeNetdump(const uint8_t *data, uint32_t len, const asio::ip::udp::endpoint& endpoint) const;

private:
	struct PlayerState
	{
		enum State {
			Init,		// initial state
			SysData,	// SYS data received
			SysOk,		// SYS_OK is ack'ed
			Ready,		// READY received
			Started,	// START_GAME is ack'ed
			Result,		// RESULT received
			Gone,		// player left
		};
		State state;
		sysdata_t sysdata;
		std::array<uint8_t, 18> gamedata;
		bool fresh = false;	// gamedata not sent yet
		result_t result;
	};

	void openNetdump();
	void sendGameData(const std::error_code& ec);
	bool allFresh() const;
	PlayerState& getPlayerState(unsigned index);
	void sendGameOver();

	void closeNetdump() {
		if (netdump != nullptr)
			fclose(netdump);
	}

	Lobby& lobby;
	const uint32_t id;
	std::string name;
	uint32_t attributes;
	Player *owner;
	uint32_t maxPlayers = 0;
	std::string password;
	uint16_t frameNum = 0;
	enum { Init, SyncStarted, InGame, GameOver, Result } roomState = Init;
	std::vector<Player *> players;
	std::vector<PlayerState> playerState;
	asio::steady_timer timer;
	LobbyServer& server;
	const Game game;
	FILE *netdump = nullptr;
	asio::steady_timer timeLimit;
	int pointLimit = 0;
};

class Lobby
{
public:
	Lobby(LobbyServer& server, uint32_t id, const std::string& name)
		: server(server), id(id), name(name)
	{
		assert(name.length() <= 16);
		/* Test player and room
		Player *p = new Player(server, asio::ip::udp::endpoint(), 0x4001);
		p->setLobby(this);
		p->setName("dummy");
		Room *room = addRoom("test", 1, p);
		room->setMaxPlayers(8);
		*/
	}

	LobbyServer& getServer() const {
		return server;
	}
	const uint32_t getId() const {
		return id;
	}
	const std::string& getName() const {
		return name;
	}

	uint32_t getPlayerCount() const {
		return (uint32_t)players.size();
	}
	void addPlayer(Player *player);
	void removePlayer(Player *player);

	const std::vector<Player *>& getPlayers() const {
		return players;
	}

	uint32_t getRoomCount() const {
		return (uint32_t)rooms.size();
	}
	// For a lobby on another server
	void setReported(const std::string& name, uint32_t players, uint32_t rooms) {
		this->name = name;
		reportedPlayers = players;
		reportedRooms = rooms;
		remote = available = true;
	}
	void setUnavailable() {
		available = false;
	}
	bool isAvailable() const {
		return available;
	}
	uint32_t getListedPlayerCount() const {
		return remote ? reportedPlayers : getPlayerCount();
	}
	uint32_t getListedRoomCount() const {
		return remote ? reportedRooms : getRoomCount();
	}
	Room *getRoom(uint32_t id) const;
	std::vector<Room *> getRooms() const;
	Room *addRoom(const std::string& name, uint32_t attributes, Player *owner, asio::io_context& io_context);
	void removeRoom(Room *room);

private:
	LobbyServer& server;
	const uint32_t id;
	std::string name;
	std::vector<Player *> players;
	std::map<uint32_t, Room *> rooms;
	uint32_t nextRoomId = 0x2001;
	bool remote = false;
	bool available = true;
	uint32_t reportedPlayers = 0;
	uint32_t reportedRooms = 0;
};

class Server
{
public:
	virtual ~Server() {}

	Server(uint16_t port, asio::io_context& io_context)
		: io_context(io_context),
		  socket(io_context, asio::ip::udp::endpoint(bindAddress(), port))
	{
		asio::socket_base::reuse_address option(true);
		socket.set_option(option);
	}

	void start() {
		read();
	}

protected:
	void read();
	// Called for each packet in the datagram
	virtual void handlePacket(const uint8_t *data, size_t len) = 0;
	// Called after all packets have been handled
	virtual void handlePacketDone() {
	}
	// Hook to dump all UDP data received
	virtual void dump(const uint8_t* data, size_t len) {
	}

	asio::io_context& io_context;
	asio::ip::udp::socket socket;
	std::array<uint8_t, 1510> recvbuf;
	asio::ip::udp::endpoint source;	// source endpoint when receiving packets
};

class LobbyServer : public Server
{
public:
	LobbyServer(Game game, uint16_t port, asio::io_context& io_context);

	void addLobby(const std::string& name)
	{
		assert(lobbies.size() < 10);
		uint32_t id = (uint32_t)(lobbies.size() + LOBBY_ID_BASE);
		lobbies.emplace_back(*this, id, name);
	}
	virtual Lobby *getLobby(uint32_t id)
	{
		id -= LOBBY_ID_BASE;
		if (id >= lobbies.size())
			return nullptr;
		return &lobbies[id];
	}

	void addPlayer(Player *player);
	void removePlayer(Player *player);
	void send(Packet& packet, const asio::ip::udp::endpoint& endpoint);

	const Game game;

protected:
	void dump(const uint8_t* data, size_t len) override;
	void handlePacket(const uint8_t *data, size_t len) override;
	void handlePacketDone() override;
	// Game-specific packet handling called before normal handling to be overridden by subclasses.
	// Returns true if the packet was handled.
	virtual bool handlePacket(Player *player, const uint8_t *data, size_t len) {
		return false;
	}
	// A player sent here by another server, or nullptr
	virtual Player *acceptPlayer(const uint8_t *data, size_t len) {
		return nullptr;
	}
	virtual bool handleServerPacket(const uint8_t *data, size_t len) {
		return false;
	}
	void startTimer();
	void writeLobbyList();

	std::vector<Lobby> lobbies;
	using PlayerMap = std::map<asio::ip::udp::endpoint, Player *>;
	PlayerMap players;
	asio::steady_timer timer;
	// Current player and packets during packet handling
	Player *player = nullptr;
	Packet replyPacket;
	Packet relayPacket;
	static constexpr uint32_t LOBBY_ID_BASE = 0x3001;
};

class OuttriggerServer : public LobbyServer
{
public:
	OuttriggerServer(uint16_t port, asio::io_context& io_context);
	Lobby *getLobby(uint32_t id) override {
		// the game may know our only lobby by the id the master gave it
		return hasMaster ? &lobbies[0] : LobbyServer::getLobby(id);
	}

protected:
	bool handlePacket(Player *player, const uint8_t *data, size_t len) override;
	Player *acceptPlayer(const uint8_t *data, size_t len) override;
	bool handleServerPacket(const uint8_t *data, size_t len) override;

private:
	void handOver(Player *player, const asio::ip::udp::endpoint& server, Packet::Command request, uint32_t lobbyId, uint32_t seq);
	void report();
	Lobby *listServer(const std::string& name, uint32_t& status);
	uint32_t addressCode(const asio::ip::udp::endpoint& endpoint);
	using Hosts = std::map<std::string, std::set<asio::ip::address>>;
	bool addHost(const std::string& host);
	void resolve(Hosts::iterator it);
	bool isAllowed(const asio::ip::address& address) const;
	bool isMasterUp() const {
		return hasMaster && masterStatus == Listed && masterSeen + std::chrono::seconds(5) >= Clock::now();
	}

	struct GameServer
	{
		asio::ip::udp::endpoint endpoint;
		time_point lastReport;
	};
	// On the master, by lobby id
	std::map<uint32_t, GameServer> gameServers;
	bool isMaster = false;
	BLOWFISH_CTX codeKey;
	// On the other servers
	bool hasMaster = false;
	asio::ip::udp::endpoint master;		// port 0 until its name is resolved
	uint16_t masterPort = 0;
	time_point masterSeen;
	uint32_t masterStatus = Unverified;
	uint32_t masterCode = 0;
	asio::steady_timer reportTimer;
	// The master's ALLOWLIST, or the host in MASTER_SERVER, with their addresses
	Hosts hosts;
	asio::ip::udp::resolver resolver;
	asio::steady_timer resolveTimer;
	static constexpr uint8_t ReportCommand = 0x7f;
	static constexpr uint32_t ReportMagic = 0x4b41474e;
	enum Status : uint32_t { Listed, Unverified, NotAllowed, BadName, NameTaken, Full };
	static constexpr size_t MaxLobbies = 10;
	static constexpr int MaxPerAddress = 3;		// without an allowlist
	static constexpr const char *Key = "reggirttuO";
	static constexpr uint32_t HandoverMagic = 0x4b414745;
	static constexpr uint32_t HandoverSize = 36;
};

class BootstrapServer : public Server
{
public:
	BootstrapServer(uint16_t port, asio::io_context& io_context)
		: Server(port, io_context)
	{
		if (isHosted(Game::Bomberman))
			bombermanServer = std::make_unique<LobbyServer>(Game::Bomberman, BOMBERMAN_PORT, io_context);
		if (isHosted(Game::Outtrigger))
			outtriggerServer = std::make_unique<OuttriggerServer>(OUTTRIGGER_PORT, io_context);
		else if (!getConfig("MODE").empty() || !getConfig("MASTER_SERVER").empty())
			throw std::runtime_error("MODE and MASTER_SERVER are only for Outtrigger, which isn't in GAMES");
		if (isHosted(Game::PropellerA))
			propellerServer = std::make_unique<LobbyServer>(Game::PropellerA, PROPELLERA_PORT, io_context);
		// Players keep their id on other servers, so it must differ from those given there
		// and before a restart
		if (getConfig("MODE") == "master" || !getConfig("MASTER_SERVER").empty())
			nextUserId = 0x10000000 + std::random_device()() % 0x60000000;
	}

	void start();

private:
	void handlePacket(const uint8_t *data, size_t len) override;

	uint32_t nextUserId = 0x1001;
	// null if not hosted
	std::unique_ptr<LobbyServer> bombermanServer;
	std::unique_ptr<OuttriggerServer> outtriggerServer;
	std::unique_ptr<LobbyServer> propellerServer;
	static constexpr uint16_t BOMBERMAN_PORT = 9091;
	static constexpr uint16_t OUTTRIGGER_PORT = 9092;
	static constexpr uint16_t PROPELLERA_PORT = 9093;
	static constexpr const char *OuttriggerKey = "reggirttuO";
	static constexpr const char *PropellerKey = "ArelleporP";
};
