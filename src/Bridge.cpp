// Winsock has to be included before Windows.h
#include <winsock2.h>
#include <ws2tcpip.h>
#include <Windows.h>

#include "Bridge.h"
#include "Log.h"
#include "version.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <map>

#pragma comment(lib, "Ws2_32.lib")

static constexpr int kReconnectDelay = 2000;	// milliseconds
static constexpr int kPollDelay = 100;			// milliseconds between checking for messages to send
static constexpr size_t kMaxQueuedMessages = 256;	// the oldest are dropped if the launcher stops reading
static constexpr size_t kMaxLineLength = 64 * 1024;	// longer lines from the launcher are garbage, so the connection is reset

// Reads deal types the launcher sends as hexadecimal, separated by commas, eg. "4773ffe0,4773ffe3"
static std::vector<int32_t> ParseDealTypes(const std::string& text)
{
	std::vector<int32_t> types;
	size_t start = 0;
	while (start < text.size())
	{
		size_t end = text.find(',', start);
		if (end == std::string::npos)
		{
			end = text.size();
		}
		// An empty item (eg. "a,,b" or a trailing comma) isn't a deal of type 0
		if (end > start)
		{
			types.push_back(static_cast<int32_t>(std::strtoul(text.substr(start, end - start).c_str(), nullptr, 16)));
		}
		start = end + 1;
	}
	return types;
}

// Reads a city's size in tiles from the launcher, kept between 1 and 4 (the largest city in SimCity 4). A size of 0 or less, eg.
// from a bad message, would match no tile and silently skip every deal, and a huge one could overflow when it's added to a tile.
static int32_t ParseCitySize(const std::string& text)
{
	int32_t size = std::atoi(text.c_str());
	if (size < 1)
	{
		size = 1;
	}
	if (size > 4)
	{
		size = 4;
	}
	return size;
}

Bridge::~Bridge()
{
	// Joining a thread while the DLL unloads can deadlock, so if Stop() wasn't called, let the thread die with the game
	if (thread.joinable())
	{
		thread.detach();
	}
}

bool Bridge::Start()
{
	char* value = nullptr;
	size_t length = 0;
	if (_dupenv_s(&value, &length, "SC4MP_BRIDGE_PORT") != 0 || !value)
	{
		return false;
	}

	int number = std::atoi(value);
	std::free(value);

	if (number <= 0 || number > 65535)
	{
		Log::Line("SC4MP_BRIDGE_PORT isn't a valid port, so the bridge is off");
		return false;
	}

	port = static_cast<unsigned short>(number);
	thread = std::thread(&Bridge::Run, this);

	return true;
}

void Bridge::Stop()
{
	if (!thread.joinable())
	{
		return;
	}

	{
		// Set under the lock, so Wait() can't miss it
		std::lock_guard<std::mutex> lock(mutex);
		stopping = true;
	}
	stopped.notify_all();
	thread.join();
}

bool Bridge::IsEnabled() const
{
	return port != 0;
}

void Bridge::SetNotifyHandler(NotifyHandler handler)
{
	notifyHandler = std::move(handler);
}

void Bridge::SetStatusHandler(StatusHandler handler)
{
	statusHandler = std::move(handler);
}

void Bridge::SetServerHandler(ServerHandler handler)
{
	serverHandler = std::move(handler);
}

void Bridge::SetProgressHandler(ProgressHandler handler)
{
	progressHandler = std::move(handler);
}

void Bridge::SetRefreshHandler(RefreshHandler handler)
{
	refreshHandler = std::move(handler);
}

void Bridge::SetGuardHandler(GuardHandler handler)
{
	guardHandler = std::move(handler);
}

void Bridge::SetAlertHandler(AlertHandler handler)
{
	alertHandler = std::move(handler);
}

bool Bridge::IsConnected() const
{
	return connected;
}

void Bridge::SetClaimHandler(ClaimHandler handler)
{
	claimHandler = std::move(handler);
}

void Bridge::SetPlayingHandler(PlayingHandler handler)
{
	playingHandler = std::move(handler);
}

void Bridge::SetTakeoverHandler(TakeoverHandler handler)
{
	takeoverHandler = std::move(handler);
}

void Bridge::SetNeighborConnectionsHandler(NeighborConnectionsHandler handler)
{
	neighborConnectionsHandler = std::move(handler);
}

void Bridge::SetNeighborDealsHandler(NeighborDealsHandler handler)
{
	neighborDealsHandler = std::move(handler);
}

void Bridge::SetSyncedHandler(SyncedHandler handler)
{
	syncedHandler = std::move(handler);
}

void Bridge::SetNeighborConnectionsRemovedHandler(NeighborConnectionsRemovedHandler handler)
{
	neighborConnectionsRemovedHandler = std::move(handler);
}

void Bridge::SetNeighborSavedHandler(NeighborSavedHandler handler)
{
	neighborSavedHandler = std::move(handler);
}

void Bridge::SetRegionCitySavedHandler(RegionCitySavedHandler handler)
{
	regionCitySavedHandler = std::move(handler);
}

void Bridge::SetAutosaveHandler(AutosaveHandler handler)
{
	autosaveHandler = std::move(handler);
}

void Bridge::SetClaimPromptHandler(ClaimPromptHandler handler)
{
	claimPromptHandler = std::move(handler);
}

void Bridge::SetLostHandler(LostHandler handler)
{
	lostHandler = std::move(handler);
}

void Bridge::Send(JsonWriter message)
{
	if (!IsEnabled())
	{
		return;
	}

	message.Add("time", static_cast<int64_t>(std::time(nullptr)));

	std::lock_guard<std::mutex> lock(mutex);
	queue.push_back(message.ToString());
	while (queue.size() > kMaxQueuedMessages)
	{
		queue.pop_front();
	}
}

void Bridge::Run()
{
	WSADATA wsaData{};
	if (WSAStartup(MAKEWORD(2, 2), &wsaData) != 0)
	{
		Log::Line("Unable to start Winsock, so the bridge is off");
		return;
	}

	Log::Line("Connecting to the launcher on port " + std::to_string(port));

	bool failedBefore = false;
	bool wasConnected = false;	// the launcher was connected before, so not reaching it means it closed
	bool lostReported = false;

	while (!stopping)
	{
		SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
		if (s == INVALID_SOCKET)
		{
			Wait(kReconnectDelay);
			continue;
		}

		sockaddr_in address{};
		address.sin_family = AF_INET;
		address.sin_port = htons(port);
		inet_pton(AF_INET, "127.0.0.1", &address.sin_addr);

		// Connecting to localhost fails right away if nothing is listening, so this doesn't hang
		if (connect(s, reinterpret_cast<sockaddr*>(&address), sizeof(address)) == 0)
		{
			Log::Line("Connected to the launcher");
			failedBefore = false;
			wasConnected = true;
			lostReported = false;

			// Send events right away instead of batching them
			BOOL noDelay = TRUE;
			setsockopt(s, IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<const char*>(&noDelay), sizeof(noDelay));

			connected = true;
			Talk(s);
			connected = false;

			Log::Line("Disconnected from the launcher");
		}
		else
		{
			if (!failedBefore)
			{
				// Only once, so the log isn't flooded while the launcher is gone
				Log::Line("Unable to connect to the launcher, retrying every few seconds");
				failedBefore = true;
			}

			// Only after a reconnect fails, so a dropped connection the launcher takes back right away doesn't warn
			if (wasConnected && !lostReported)
			{
				lostReported = true;
				if (lostHandler)
				{
					lostHandler();
				}
			}
		}

		closesocket(s);
		Wait(kReconnectDelay);
	}

	WSACleanup();
}

void Bridge::Talk(uintptr_t s)
{
	JsonWriter hello;
	hello.Add("type", "hello");
	hello.Add("version", PLUGIN_VERSION_STR);
	hello.Add("time", static_cast<int64_t>(std::time(nullptr)));
	if (!SendLine(s, hello.ToString()))
	{
		return;
	}

	std::string incoming;

	while (!stopping)
	{
		// Send what the game queued
		std::deque<std::string> outgoing;
		{
			std::lock_guard<std::mutex> lock(mutex);
			outgoing.swap(queue);
		}
		while (!outgoing.empty())
		{
			if (!SendLine(s, outgoing.front()))
			{
				// Put the unsent messages back, so they're sent after reconnecting
				std::lock_guard<std::mutex> lock(mutex);
				queue.insert(queue.begin(), outgoing.begin(), outgoing.end());
				return;
			}
			outgoing.pop_front();
		}

		// Wait a little for messages from the launcher
		fd_set readable;
		FD_ZERO(&readable);
		FD_SET(s, &readable);
		timeval timeout{ 0, kPollDelay * 1000 };

		int ready = select(0, &readable, nullptr, nullptr, &timeout);
		if (ready == SOCKET_ERROR)
		{
			return;
		}
		if (ready == 0)
		{
			continue;
		}

		char buffer[4096];
		int received = recv(s, buffer, sizeof(buffer), 0);
		if (received <= 0)
		{
			return;	// the launcher closed the connection
		}
		incoming.append(buffer, received);

		size_t end;
		while ((end = incoming.find('\n')) != std::string::npos)
		{
			std::string line = incoming.substr(0, end);
			incoming.erase(0, end + 1);
			HandleLine(line);
		}

		if (incoming.size() > kMaxLineLength)
		{
			Log::Line("Received a line that's too long from the launcher, reconnecting");
			return;
		}
	}
}

bool Bridge::SendLine(uintptr_t s, const std::string& line)
{
	std::string data = line + "\n";

	size_t sent = 0;
	while (sent < data.size())
	{
		int result = send(s, data.data() + sent, static_cast<int>(data.size() - sent), 0);
		if (result == SOCKET_ERROR)
		{
			return false;
		}
		sent += result;
	}

	return true;
}

void Bridge::HandleLine(const std::string& line)
{
	if (line.empty() || line == "\r")
	{
		return;
	}

	std::map<std::string, std::string> message;
	if (!Json::ParseObject(line, message))
	{
		Log::Line("Ignored a message from the launcher that isn't a JSON object: " + line.substr(0, 200));
		return;
	}

	const std::string& type = message["type"];
	const std::string& text = message["text"];

	if (type == "notify")
	{
		// Chat and save results, shown in the chat panel
		Log::Line("Launcher: " + text);

		if (notifyHandler)
		{
			notifyHandler(text, message["history"] == "true", message["name"], message["color"], message["self"] == "true");	// "self": the player's own message
		}
	}
	else if (type == "alert")
	{
		Log::Line("Launcher (alert): " + text);

		// Also kept in the chat panel, since the message box goes away
		if (notifyHandler)
		{
			notifyHandler(text, false, std::string(), message["color"], false);	// a failed save's color
		}

		// Shown in a dialog like the game's, with the launcher's title and body (which can have several lines). Older
		// launchers send neither, so a failed save's are made from its text.
		std::string title = message["title"];
		std::string body = message["body"];
		if (body.empty())
		{
			body = text;
		}
		const std::string failedSave = "Save push failed! ";
		if (title.empty() && body.compare(0, failedSave.size(), failedSave) == 0)
		{
			title = "Save failed";
			body = body.substr(failedSave.size());
		}
		if (title.empty())
		{
			title = "SC4MP";
		}

		if (alertHandler)
		{
			alertHandler(title, body);
		}
	}
	else if (type == "status")
	{
		// The save status, shown in the chat panel's title bar
		Log::Line("Launcher (status): " + message["state"] + " " + text);

		if (statusHandler)
		{
			statusHandler(message["state"], text);
		}
	}
	else if (type == "progress")
	{
		// How far a save push is, shown as the chat panel's last line until it's cleared. Not logged, since it comes often.
		if (progressHandler)
		{
			progressHandler(text);
		}
	}
	else if (type == "refresh")
	{
		// How far the launcher's region refresh is, shown in a notice in the game until it's cleared. Not logged, since it comes often.
		if (refreshHandler)
		{
			refreshHandler(text, std::atoi(message["percent"].c_str()));
		}
	}
	else if (type == "server")
	{
		Log::Line("Launcher (server): " + message["name"]);

		if (serverHandler)
		{
			serverHandler(message["name"]);
		}
	}
	else if (type == "guard")
	{
		// The open city belongs to another mayor, so the player's saves won't be kept
		Log::Line("Launcher (guard): " + message["city"] + " belongs to " + message["owner"]);

		if (guardHandler)
		{
			guardHandler(message["owner"], message["city"], message["path"]);
		}
	}
	else if (type == "claims_reset")
	{
		// The launcher's list of cities that belong to other mayors follows, one "claim" each
		if (claimHandler)
		{
			claimHandler(true, std::string(), std::string(), std::string());
		}
	}
	else if (type == "claim")
	{
		if (claimHandler)
		{
			claimHandler(false, message["owner"], message["city"], message["path"]);
		}
	}
	else if (type == "playing_reset")
	{
		// The launcher's list of cities other players have open right now follows, one "playing" each
		if (playingHandler)
		{
			playingHandler(true, std::string(), 0, 0, false);
		}
	}
	else if (type == "playing")
	{
		// The launcher calls the tile's second number y, as the server does; the game calls it z. Launchers that don't send "idle" mean not idle.
		std::string idle;
		if (message["idle"] == "true")
		{
			idle = " (idle)";
		}
		Log::Line("Launcher (playing): " + message["mayor"] + " has " + message["x"] + ", " + message["y"] + " open in " + message["region"] + idle);

		if (playingHandler)
		{
			playingHandler(false, message["region"], std::atoi(message["x"].c_str()), std::atoi(message["y"].c_str()), message["idle"] == "true");
		}
	}
	else if (type == "autosave")
	{
		// The open city is the player's, so it's saved every so often
		std::string now;
		if (message["now"] == "true")
		{
			now = ", and now";
		}
		Log::Line("Launcher (autosave): " + message["path"] + " every " + message["minutes"] + " minutes" + now);

		if (autosaveHandler)
		{
			autosaveHandler(message["path"], std::atoi(message["minutes"].c_str()), message["now"] == "true");
		}
	}
	else if (type == "claim_prompt")
	{
		// The open city's last mayor's claim expired, so the player is asked whether to claim it
		Log::Line("Launcher (claim prompt): " + message["path"]);

		if (claimPromptHandler)
		{
			claimPromptHandler(message["path"], message["title"], message["text"], std::atoi(message["minutes"].c_str()));
		}
	}
	else if (type == "takeover")
	{
		// The player is taking over the open city, which still has the last mayor's name
		Log::Line("Launcher (takeover): " + message["path"] + " is taken over by " + message["mayor"]);

		if (takeoverHandler)
		{
			takeoverHandler(message["path"], message["mayor"]);
		}
	}
	else if (type == "neighbor_connections")
	{
		// A neighbour's savegame was replaced with new connections to the open city
		Log::Line("Launcher (neighbor_connections): " + message["x"] + ", " + message["z"]);

		if (neighborConnectionsHandler)
		{
			NeighborAdvice advice;
			advice.advisor = message["advisor"];
			advice.mayor = message["mayor"];
			advice.city = message["city"];
			advice.networks = message["networks"];
			advice.cellX = std::atoi(message["cell_x"].c_str());
			advice.cellZ = std::atoi(message["cell_z"].c_str());
			advice.loaded = message["loaded"] == "true";
			neighborConnectionsHandler(message["path"], std::atoi(message["x"].c_str()), std::atoi(message["z"].c_str()), message["title"], message["text"], advice);
		}
	}
	else if (type == "neighbor_connections_removed")
	{
		// A neighbour's savegame was replaced without some of its connections to the open city
		Log::Line("Launcher (neighbor_connections_removed): " + message["x"] + ", " + message["z"] + ": " + message["connections"]);

		if (neighborConnectionsRemovedHandler)
		{
			// "type,x,z;type,x,z"
			std::vector<Connection> connections;
			const std::string& text = message["connections"];
			size_t start = 0;
			while (start < text.size())
			{
				size_t end = text.find(';', start);
				if (end == std::string::npos)
				{
					end = text.size();
				}
				Connection connection;
				if (sscanf_s(text.substr(start, end - start).c_str(), "%u,%d,%d", &connection.type, &connection.x, &connection.z) == 3)
				{
					connections.push_back(connection);
				}
				start = end + 1;
			}
			neighborConnectionsRemovedHandler(message["path"], std::atoi(message["x"].c_str()), std::atoi(message["z"].c_str()), message["text"], connections);
		}
	}
	else if (type == "synced")
	{
		// Answered once the game has what the launcher posted before it
		Log::Line("Launcher (synced): " + message["hashcode"]);
		if (syncedHandler)
		{
			syncedHandler(message["hashcode"]);
		}
	}
	else if (type == "neighbor_saved")
	{
		// A city in the open city's region was saved by its mayor and downloaded
		if (neighborSavedHandler)
		{
			neighborSavedHandler(message["path"], std::atoi(message["x"].c_str()), std::atoi(message["z"].c_str()));
		}
	}
	else if (type == "region_city_saved")
	{
		// A city was saved by its mayor and downloaded while no city was open. Not logged here, since the game thread logs what it did with it.
		if (regionCitySavedHandler)
		{
			regionCitySavedHandler(message["region"], std::atoi(message["x"].c_str()), std::atoi(message["z"].c_str()));
		}
	}
	else if (type == "neighbor_deals")
	{
		// A neighbour's savegame was replaced with new or cancelled deals with the open city, or the city loaded with new ones
		Log::Line("Launcher (neighbor_deals): " + message["x"] + ", " + message["z"] + ": added " + message["added"] + ", removed " + message["removed"]);

		if (neighborDealsHandler)
		{
			NeighborDeals deals;
			deals.added = ParseDealTypes(message["added"]);
			deals.removed = ParseDealTypes(message["removed"]);
			deals.mayor = message["mayor"];
			deals.city = message["city"];
			deals.addedText = message["added_text"];
			deals.removedText = message["removed_text"];
			deals.cityX = std::atoi(message["city_x"].c_str());
			deals.cityZ = std::atoi(message["city_z"].c_str());
			if (!message["city_size"].empty())
			{
				deals.citySize = ParseCitySize(message["city_size"]);
			}
			if (!message["neighbor_size"].empty())
			{
				deals.neighborSize = ParseCitySize(message["neighbor_size"]);
			}
			deals.loaded = message["loaded"] == "true";
			neighborDealsHandler(message["path"], std::atoi(message["x"].c_str()), std::atoi(message["z"].c_str()), message["title"], message["text"], deals);
		}
	}
	else
	{
		// Newer launchers may send more types, which this version just ignores
		Log::Line("Ignored a message from the launcher with type \"" + type + "\"");
	}
}

void Bridge::Wait(int milliseconds)
{
	std::unique_lock<std::mutex> lock(mutex);
	stopped.wait_for(lock, std::chrono::milliseconds(milliseconds), [this]() { return stopping.load(); });
}
