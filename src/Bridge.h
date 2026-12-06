#pragma once
#include "Json.h"

#include <atomic>
#include <condition_variable>
#include <deque>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

// Talks to the SC4MP launcher over a local socket, using one JSON object per line.
//
// The game thread only adds messages to a queue. A background thread connects, sends and
// receives, so the game never waits on the network, and reconnects if the launcher goes away.
class Bridge
{
public:
	~Bridge();

	// Starts the background thread if the launcher passed a port in SC4MP_BRIDGE_PORT.
	// Returns false if it didn't (eg. single player), and then everything else does nothing.
	bool Start();

	// Stops the background thread. Call it before the DLL unloads.
	void Stop();

	bool IsEnabled() const;

	// Called on the bridge thread with each line the launcher sends to show in game (chat, save results and alerts).
	// `history` is true for the recent lines the launcher sends when the game connects. Chat comes with the player's `name`
	// and the launcher's `color` for it (eg. "[46,125,50]"). Other lines have no name, and save results have a color too. Set it before Start().
	using NotifyHandler = std::function<void(const std::string& text, bool history, const std::string& name, const std::string& color, bool own)>;
	void SetNotifyHandler(NotifyHandler handler);

	// Called on the bridge thread with the launcher's save status (eg. "saved", "Saved 13:01") and the server's name. Set them before Start().
	using StatusHandler = std::function<void(const std::string& state, const std::string& text)>;
	using ServerHandler = std::function<void(const std::string& name)>;
	void SetStatusHandler(StatusHandler handler);
	void SetServerHandler(ServerHandler handler);

	// Called on the bridge thread with how far the launcher's save push is (eg. "Saving... (120/3,456KB)"), or an empty
	// `text` when it's over. Set it before Start().
	using ProgressHandler = std::function<void(const std::string& text)>;
	void SetProgressHandler(ProgressHandler handler);

	// Called on the bridge thread with how far the launcher's region refresh is (eg. "Refreshing regions... (42%)", and `percent`
	// from 0 to 100, or -1 when it can't tell), or an empty `text` when it's over. Set it before Start().
	using RefreshHandler = std::function<void(const std::string& text, int32_t percent)>;
	void SetRefreshHandler(RefreshHandler handler);

	// Called on the bridge thread when the launcher says the city saved at `path` belongs to another mayor (`owner`). Set it before Start().
	using GuardHandler = std::function<void(const std::string& owner, const std::string& city, const std::string& path)>;
	void SetGuardHandler(GuardHandler handler);

	// Called on the bridge thread with the launcher's alerts (eg. a save the server didn't take), to show them. Set it before Start().
	using AlertHandler = std::function<void(const std::string& title, const std::string& text)>;
	void SetAlertHandler(AlertHandler handler);

	// Called on the bridge thread for the launcher's list of cities that belong to other mayors: once with `reset`, then
	// once for each city. Set it before Start().
	using ClaimHandler = std::function<void(bool reset, const std::string& owner, const std::string& city, const std::string& path)>;
	void SetClaimHandler(ClaimHandler handler);

	// Called on the bridge thread for the launcher's list of cities other players have open right now: once with `reset`, then
	// once for each city, with its region (its folder's name, eg. "Hills"), its tile (`x`, `z`) and whether the server says its
	// mayor is `idle` (eg. no save for a while). Set it before Start().
	using PlayingHandler = std::function<void(bool reset, const std::string& region, int32_t x, int32_t z, bool idle)>;
	void SetPlayingHandler(PlayingHandler handler);

	// Called on the bridge thread when the launcher says the player is taking over the city saved at `path` (an expired
	// claim, or a tile nobody claims that has another mayor's name), with the player's `mayor` name. Set it before Start().
	using TakeoverHandler = std::function<void(const std::string& path, const std::string& mayor)>;
	void SetTakeoverHandler(TakeoverHandler handler);

	// What an advisor says about a neighbour's new connections to the open city, eg. that Ann of Alpha built a road up to it
	struct NeighborAdvice
	{
		std::string advisor;	// "road", "highway", "rail", "subway", "monorail", "power" or "water" ("transportation" from launchers that don't tell them apart); empty from launchers that don't send advice
		std::string mayor;
		std::string city;
		std::string networks;	// eg. "a road", or "2 roads and an avenue"
		int32_t cellX = 0;	// the open city's cell where one of them comes in
		int32_t cellZ = 0;
		bool loaded = false;	// the city was loaded with them, so the game has already built them
	};

	// The launcher replaced the savegame of the open city's neighbour at tile `x`, `z`, which has new connections to it.
	// `text` is a line for the chat panel, eg. "Mayor Ann of Alpha has connected a road to your city.", which may be empty when
	// the launcher sends the neighbour's connections in several messages, one per advisor. Called on the bridge thread. Set it before Start().
	using NeighborConnectionsHandler = std::function<void(const std::string& path, int32_t x, int32_t z, const std::string& title, const std::string& text, const NeighborAdvice& advice)>;
	void SetNeighborConnectionsHandler(NeighborConnectionsHandler handler);

	// A neighbour's new and cancelled deals with the open city
	struct NeighborDeals
	{
		std::vector<int32_t> added;	// deal types from the open city's side, eg. 0x4773FFE0 to buy power
		std::vector<int32_t> removed;
		std::string mayor;
		std::string city;
		std::string addedText;	// for the advisor, eg. "sell us power" (from the neighbour's side)
		std::string removedText;	// eg. "buy power from them" (from the open city's side)
		int32_t cityX = 0;	// the open city's top left tile
		int32_t cityZ = 0;
		int32_t citySize = 1;	// in tiles
		int32_t neighborSize = 1;
		bool loaded = false;	// the city was loaded with them, so the game already has them
	};

	// The launcher replaced the savegame of the open city's neighbour at tile `x`, `z`, which has new or cancelled deals with it,
	// or the city was loaded with deals its neighbours made since it was saved. `text` is a line for the chat panel.
	// Called on the bridge thread. Set it before Start().
	using NeighborDealsHandler = std::function<void(const std::string& path, int32_t x, int32_t z, const std::string& title, const std::string& text, const NeighborDeals& deals)>;
	void SetNeighborDealsHandler(NeighborDealsHandler handler);

	// The open city's neighbour at tile `x`, `z` removed its end of connections to it: the open city's own end of them, as
	// (type, x, z) like its region view has them (the cell just outside its edge). `text` is a line for the chat panel.
	// Called on the bridge thread. Set it before Start().
	struct Connection
	{
		uint32_t type = 0;
		int32_t x = 0;
		int32_t z = 0;
	};
	using NeighborConnectionsRemovedHandler = std::function<void(const std::string& path, int32_t x, int32_t z, const std::string& text, const std::vector<Connection>& connections)>;
	void SetNeighborConnectionsRemovedHandler(NeighborConnectionsRemovedHandler handler);

	// The launcher downloaded the server's copy of the open city (with md5 `hashcode`), which has what its neighbours changed in it.
	// Called on the bridge thread. Set it before Start().
	using SyncedHandler = std::function<void(const std::string& hashcode)>;
	void SetSyncedHandler(SyncedHandler handler);

	// The launcher replaced the savegame of a city at tile `x`, `z` in the open city's region (`path` is the open city's savegame).
	// Called on the bridge thread. Set it before Start().
	using NeighborSavedHandler = std::function<void(const std::string& path, int32_t x, int32_t z)>;
	void SetNeighborSavedHandler(NeighborSavedHandler handler);

	// The launcher replaced the savegame of the city at tile `x`, `z` in `region` (the region's folder name, eg. "Hills") while no city
	// was open, so the region view can show what changed there. Called on the bridge thread. Set it before Start().
	using RegionCitySavedHandler = std::function<void(const std::string& region, int32_t x, int32_t z)>;
	void SetRegionCitySavedHandler(RegionCitySavedHandler handler);

	// Called on the bridge thread when the launcher says to save the city saved at `path` every `minutes` minutes (0 for
	// never), and right away with `now` (eg. a city the player just established, to claim it). Set it before Start().
	using AutosaveHandler = std::function<void(const std::string& path, int32_t minutes, bool now)>;
	void SetAutosaveHandler(AutosaveHandler handler);

	// Called on the bridge thread when the launcher says to ask the player whether to claim the city saved at `path`, whose last
	// mayor's claim expired, and then save it every `minutes` minutes (0 for never). Set it before Start().
	using ClaimPromptHandler = std::function<void(const std::string& path, const std::string& title, const std::string& text, int32_t minutes)>;
	void SetClaimPromptHandler(ClaimPromptHandler handler);

	// Called on the bridge thread when the launcher can't be reached after it was connected (eg. it was closed), once until it
	// connects again. Set it before Start().
	using LostHandler = std::function<void()>;
	void SetLostHandler(LostHandler handler);

	// Queues a message for the launcher, adding the current time. Messages wait in the queue
	// while the launcher isn't connected.
	void Send(JsonWriter message);

	// Whether the launcher is connected right now
	bool IsConnected() const;

private:
	void Run();
	void Talk(uintptr_t s);
	bool SendLine(uintptr_t s, const std::string& line);
	void HandleLine(const std::string& line);

	// Waits up to `milliseconds`, returning early if the bridge is stopping
	void Wait(int milliseconds);

	unsigned short port = 0;
	std::thread thread;
	std::atomic<bool> stopping = false;
	std::atomic<bool> connected = false;
	NotifyHandler notifyHandler;
	StatusHandler statusHandler;
	ServerHandler serverHandler;
	ProgressHandler progressHandler;
	RefreshHandler refreshHandler;
	GuardHandler guardHandler;
	ClaimHandler claimHandler;
	PlayingHandler playingHandler;
	AutosaveHandler autosaveHandler;
	ClaimPromptHandler claimPromptHandler;
	TakeoverHandler takeoverHandler;
	NeighborConnectionsHandler neighborConnectionsHandler;
	NeighborDealsHandler neighborDealsHandler;
	NeighborSavedHandler neighborSavedHandler;
	RegionCitySavedHandler regionCitySavedHandler;
	NeighborConnectionsRemovedHandler neighborConnectionsRemovedHandler;
	SyncedHandler syncedHandler;
	AlertHandler alertHandler;
	LostHandler lostHandler;

	std::mutex mutex;
	std::condition_variable stopped;
	std::deque<std::string> queue;
};
