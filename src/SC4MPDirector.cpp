#include "version.h"
#include "Bridge.h"
#include "ChatPanel.h"
#include "GuardDialog.h"
#include "Json.h"
#include "CrashGuard.h"
#include "Log.h"
#include "Text.h"

#include "cIGZCheatCodeManager.h"
#include "cIGZCOM.h"
#include "cIGZFrameWork.h"
#include "cIGZMessage2Standard.h"
#include "cIGZMessageServer2.h"
#include "cIGZString.h"
#include "cIGZWin.h"
#include "cISC4App.h"
#include "cISC4City.h"
#include "cISC4Region.h"
#include "cISC4RegionalCity.h"
#include "cRZBaseString.h"
#include "cRZMessage2COMDirector.h"
#include "GZServPtrs.h"
#include "SC4String.h"

#include <cstdio>
#include <set>
#include <string>
#include <vector>

static constexpr uint32_t kSC4MessagePostCityInit = 0x26D31EC1;
static constexpr uint32_t kSC4MessagePreCityShutdown = 0x26D31EC2;
static constexpr uint32_t kSC4MessageCityEstablished = 0x26D31EC4;
static constexpr uint32_t kSC4MessagePreSave = 0x26C63343;
static constexpr uint32_t kSC4MessagePostSave = 0x26C63345;
static constexpr uint32_t kSC4MessagePostRegionInit = 0xCBB5BB45;
static constexpr uint32_t kSC4MessagePreRegionShutdown = 0x8BB5BB46;
static constexpr uint32_t kGZMessageCheatIssued = 0x230E27AC;

// The game's windows that the chat panel goes in
static constexpr uint32_t kGZWin_WinSC4App = 0x6104489A;
static constexpr uint32_t kGZWin_SC4View3DWin = 0x9A47B417;
static constexpr uint32_t kGZWin_SC4WinRegionScreen = 0xEA659793;

// Random IDs for our cheat codes, which must not be used by any other plugin
static constexpr uint32_t kCheatSay = 0x7B3E9A52;
static constexpr uint32_t kCheatSC4MP = 0x7B3E9A53;

// This must be unique for every plugin. Generate a 32-bit random number and use it.
// DO NOT REUSE DIRECTOR IDS EVER.
static constexpr uint32_t kSC4MPDirectorID = 0x51ACC690;

// Reports what happens in game to the SC4MP launcher (see Bridge), shows the chat in game (see ChatPanel),
// and adds cheat codes for talking to the launcher: `say <message>` sends a chat message, and
// `sc4mp <command>` runs a launcher command.
// Test only (the `sc4mp windows` cheat code): writes the windows in the region screen to SC4MP.log, to find out whether the game
// shows each city's name label as a window that a badge could be attached to
//  -> windows are found with the game's own window functions (which child window is at a point), so nothing is read from the
//     game's memory directly
//  -> a window found at a point may be a grandchild rather than a child, so each line also names the window's parent
static void LogWindowTree(cIGZWin* pWin, int depth, int32_t absoluteLeft, int32_t absoluteTop, std::set<cIGZWin*>& seen)
{
	std::string caption;
	cIGZString* pCaption = pWin->GetCaption();
	if (pCaption && pCaption->ToChar())
	{
		caption = Text::ToUtf8(pCaption->ToChar());
	}

	std::string visible = "hidden";
	if (pWin->IsVisible())
	{
		visible = "visible";
	}

	uint32_t parentID = 0;
	cIGZWin* pParent = pWin->GetParentWin();
	if (pParent)
	{
		parentID = pParent->GetID();
	}

	char line[256]{};
	std::snprintf(line, sizeof(line), "%*sWindow %08X (parent %08X) at %d, %d (absolute %d, %d), %d x %d, %d children, %s, caption \"",
		depth * 2, "", pWin->GetID(), parentID, pWin->GetL(), pWin->GetT(), absoluteLeft, absoluteTop, pWin->GetW(), pWin->GetH(),
		pWin->GetChildCount(), visible.c_str());
	Log::Line(std::string(line) + caption + "\"");

	if (depth >= 6 || pWin->GetChildCount() <= 0)
	{
		return;
	}

	// Which point the game expects (the window's own or the screen's) isn't known, so the screen's is tried when the window's finds nothing
	std::vector<cIGZWin*> found;
	for (int pass = 0; pass < 2 && found.empty(); pass++)
	{
		int32_t offsetX = 0;
		int32_t offsetY = 0;
		if (pass == 1)
		{
			offsetX = absoluteLeft;
			offsetY = absoluteTop;
		}
		for (int32_t y = 0; y < pWin->GetH(); y += 4)
		{
			for (int32_t x = 0; x < pWin->GetW(); x += 4)
			{
				cIGZWin* pChild = pWin->GetChildWindowFromPoint(x + offsetX, y + offsetY);
				if (!pChild || pChild == pWin || seen.count(pChild) > 0)
				{
					continue;
				}
				seen.insert(pChild);
				found.push_back(pChild);
			}
		}
		if (pass == 1 && !found.empty())
		{
			Log::Line(std::string(depth * 2 + 2, ' ') + "(found with points relative to the screen)");
		}
	}

	for (cIGZWin* pChild : found)
	{
		LogWindowTree(pChild, depth + 1, absoluteLeft + pChild->GetL(), absoluteTop + pChild->GetT(), seen);
	}
}

// Test only: writes the region's cities to SC4MP.log with their tiles and names, to compare with the windows' places
//  -> asked tile by tile (GetCity), since GetAllCities fills a list made by the game's own, much older, C++ library
static void LogRegionCities()
{
	cISC4AppPtr pApp;
	cISC4Region* pRegion = nullptr;
	if (pApp)
	{
		pRegion = pApp->GetRegion();
	}
	if (!pRegion)
	{
		Log::Line("Cities: no region");
		return;
	}

	std::set<cISC4RegionalCity*> seen;
	for (uint32_t z = 0; z < 64; z++)
	{
		for (uint32_t x = 0; x < 64; x++)
		{
			cISC4RegionalCity* pCity = pRegion->GetCity(x, z);
			if (!pCity || seen.count(pCity) > 0)
			{
				continue;
			}
			seen.insert(pCity);

			int32_t tileX = 0;
			int32_t tileZ = 0;
			int32_t sizeX = 0;
			int32_t sizeZ = 0;
			float worldX = 0;
			float worldZ = 0;
			pCity->GetPosition(tileX, tileZ);
			pCity->GetCitySize(sizeX, sizeZ);
			pCity->GetWorldPosition(worldX, worldZ);
			cRZBaseString name;
			pCity->GetCityName(name);

			char line[160]{};
			std::snprintf(line, sizeof(line), "City at %d, %d, size %d x %d, world %.0f, %.0f: \"", tileX, tileZ, sizeX, sizeZ, worldX, worldZ);
			Log::Line(std::string(line) + Text::ToUtf8(name.ToChar()) + "\"");
		}
	}
}

class SC4MPDirector final : public cRZMessage2COMDirector
{
public:
	// cRZMessage2COMDirector's own QueryInterface calls itself for other interfaces, so pass those to the base director instead
	bool QueryInterface(uint32_t riid, void** ppvObj)
	{
		if (riid == GZCLSID::kcIGZMessageTarget2)
		{
			*ppvObj = static_cast<cIGZMessageTarget2*>(this);
			AddRef();
			return true;
		}

		return cRZCOMDllDirector::QueryInterface(riid, ppvObj);
	}

	uint32_t GetDirectorID() const
	{
		return kSC4MPDirectorID;
	}

	bool OnStart(cIGZCOM* pCOM)
	{
		Log::Line("SC4MP DLL " PLUGIN_VERSION_STR " started");
		CrashGuard::Install();

		cIGZFrameWork* const pFramework = pCOM->FrameWork();

		if (pFramework->GetState() < cIGZFrameWork::kStatePreAppInit)
		{
			// Add a hook so that we receive the framework event callbacks.
			pFramework->AddHook(this);
		}
		else
		{
			PreAppInit();
		}

		return true;
	}

	bool PostAppInit()
	{
		cIGZMessageServer2Ptr pMsgServ;

		if (pMsgServ)
		{
			uint32_t messageIDs[] = {
				kSC4MessagePostCityInit,
				kSC4MessagePreCityShutdown,
				kSC4MessageCityEstablished,
				kSC4MessagePreSave,
				kSC4MessagePostSave,
				kSC4MessagePostRegionInit,
				kSC4MessagePreRegionShutdown,
			};

			for (uint32_t messageID : messageIDs)
			{
				pMsgServ->AddNotification(this, messageID);
			}
		}

		// The bridge thread only queues the lines; the panel shows them on the game thread
		bridge.SetNotifyHandler([this](const std::string& text, bool history, const std::string& name, const std::string& color, bool own) { chat.Post(text, history, name, color, own); });
		bridge.SetStatusHandler([this](const std::string& state, const std::string& text) { chat.PostStatus(state, text); });
		bridge.SetServerHandler([this](const std::string& name) { chat.PostServerName(name); });
		bridge.SetProgressHandler([this](const std::string& text) { chat.PostProgress(text); });
		bridge.SetRefreshHandler([this](const std::string& text, int32_t percent) { guard.PostRefresh(text, percent); });
		bridge.SetGuardHandler([this](const std::string& owner, const std::string& city, const std::string& path) { guard.Post(owner, city, path); });
		bridge.SetAlertHandler([this](const std::string& title, const std::string& text) { guard.PostAlert(title, text); });
		bridge.SetClaimHandler([this](bool reset, const std::string& owner, const std::string& city, const std::string& path) { guard.PostClaim(reset, owner, city, path); });
		bridge.SetPlayingHandler([this](bool reset, const std::string& region, int32_t x, int32_t z, bool idle) { guard.PostPlaying(reset, region, x, z, idle); });
		bridge.SetTakeoverHandler([this](const std::string& path, const std::string& mayor) { guard.PostTakeover(path, mayor); });
		bridge.SetNeighborConnectionsHandler([this](const std::string& path, int32_t x, int32_t z, const std::string& title, const std::string& text, const Bridge::NeighborAdvice& advice)
		{
			guard.PostNeighborConnections(path, x, z, title, text, advice);
			if (!text.empty())
			{
				chat.Post(text, false);
			}
		});
		bridge.SetNeighborConnectionsRemovedHandler([this](const std::string& path, int32_t x, int32_t z, const std::string& text, const std::vector<Bridge::Connection>& connections)
		{
			guard.PostNeighborConnectionsRemoved(path, x, z, connections);
			if (!text.empty())
			{
				chat.Post(text, false);
			}
		});
		bridge.SetSyncedHandler([this](const std::string& hashcode) { guard.PostSynced(hashcode); });
		guard.SetSyncedHandler([this](const std::string& hashcode)
		{
			JsonWriter message;
			message.Add("type", "synced");
			message.Add("hashcode", hashcode);
			bridge.Send(message);
		});
		bridge.SetNeighborSavedHandler([this](const std::string& path, int32_t x, int32_t z) { guard.PostNeighborSaved(path, x, z); });
		bridge.SetNeighborDealsHandler([this](const std::string& path, int32_t x, int32_t z, const std::string& title, const std::string& text, const Bridge::NeighborDeals& deals)
		{
			guard.PostNeighborDeals(path, x, z, title, text, deals);
			if (!text.empty())
			{
				chat.Post(text, false);
			}
		});
		bridge.SetAutosaveHandler([this](const std::string& path, int32_t minutes, bool now) { guard.PostAutosave(path, minutes, now); });
		bridge.SetClaimPromptHandler([this](const std::string& path, const std::string& title, const std::string& text, int32_t minutes) { guard.PostClaimPrompt(path, title, text, minutes); });
		guard.SetAutosavingHandler([this]() { chat.PostProgress("Autosaving..."); });	// the last line of the chat until the launcher has pushed it

		// Without the launcher, saves don't reach the server, so say so in the panel's status, in chat and in an alert. The launcher
		// sends its status again if it connects again.
		bridge.SetLostHandler([this]()
		{
			chat.PostStatus("disconnected", "Launcher closed");
			guard.PostRefresh(std::string(), -1);	// a refresh it was doing is over
			guard.PostPlaying(true, std::string(), 0, 0, false);	// who's playing where can't be kept up to date without it
			chat.Post("The SC4MP Launcher closed, so your saves won't reach the server.", false, std::string(), "[206,52,52]");
			guard.PostAlert(
				"Launcher closed",
				"The SC4MP Launcher has closed, so your city can no longer be saved to the server.\n\n"
				"To keep playing, exit SimCity 4 and rejoin the server from the launcher.");
		});

		// In single player, only log what happens
		if (!bridge.Start())
		{
			Log::Line("Not started by the SC4MP launcher (SC4MP_BRIDGE_PORT isn't set), so the bridge is off");
			return true;
		}

		RegisterCheats();

		chat.Start(
			[this](const std::string& text) { SendChat(text); },
			[this](const std::string& command) { SendCommand(command); });

		// The city's view, or the region's for alerts that come after leaving the city (eg. a failed save)
		guard.Start([]()
		{
			cIGZWin* pView = GetSC4AppChild(kGZWin_SC4View3DWin);
			if (pView && pView->IsVisible())
			{
				return pView;
			}
			return GetSC4AppChild(kGZWin_SC4WinRegionScreen);
		});

		return true;
	}

	// The game's windows still exist here, but not after the app shuts down
	bool PreAppShutdown()
	{
		guard.Stop();
		chat.Stop();
		return true;
	}

	bool PostAppShutdown()
	{
		bridge.Stop();
		return true;
	}

	bool DoMessage(cIGZMessage2* pMsg)
	{
		// All of SC4's messages are cIGZMessage2Standard, so we always cast to it.
		cIGZMessage2Standard* pStandardMsg = static_cast<cIGZMessage2Standard*>(pMsg);

		switch (pStandardMsg->GetType())
		{
		case kSC4MessagePostCityInit:
			PostCityInit(static_cast<cISC4City*>(pStandardMsg->GetVoid1()));
			break;
		case kSC4MessageCityEstablished:
			SendCityEvent("city_established", "Established city");
			break;
		case kSC4MessagePreSave:
			SendCityEvent("pre_save", "Saving city");
			guard.CitySaving();
			break;
		case kSC4MessagePostSave:
			SendCityEvent("saved", "Saved city");
			guard.CitySaved();
			break;
		case kSC4MessagePreCityShutdown:
			guard.Detach();
			guard.HideAutosaveNotice();
			guard.HideRefreshNotice();
			chat.Detach();
			SendCityEvent("city_exited", "Exiting city");
			break;
		case kSC4MessagePostRegionInit:
		{
			RegionLoaded();
			cIGZWin* pRegionScreen = GetSC4AppChild(kGZWin_SC4WinRegionScreen);
			chat.Attach(pRegionScreen, true);
			guard.ShowPlayingNow(pRegionScreen);
			break;
		}
		case kSC4MessagePreRegionShutdown:
			guard.HideRefreshNotice();	// it's in the region view, which the game is about to free
			guard.HidePlayingNow();	// likewise
			chat.Detach();
			break;
		case kGZMessageCheatIssued:
			CheatIssued(pStandardMsg->GetData1(), static_cast<cIGZString*>(pStandardMsg->GetVoid2()));
			break;
		}

		return true;
	}

private:
	void PostCityInit(cISC4City* pCity)
	{
		if (!pCity)
		{
			return;
		}

		bool established = pCity->GetEstablished();
		std::string name = GetCityName(pCity);

		if (established)
		{
			Log::Line("Loaded city: " + name);
		}
		else
		{
			Log::Line("Loaded city in God Mode: " + name);
		}

		// The launcher finds the city's tile (and who owns it) from its savegame
		cRZBaseString path;
		pCity->GetCitySaveFilePath(path);

		JsonWriter message;
		message.Add("type", "city_loaded");
		message.Add("name", name);
		message.Add("established", established);
		message.Add("path", Text::ToUtf8(path.ToChar()));
		bridge.Send(message);

		// Before the game's own prompts (eg. to reconcile the edges), if the launcher already said whose city it is
		guard.CityOpened(Text::ToUtf8(path.ToChar()));
		guard.HidePlayingNow();	// they're in the region view, which the city replaces

		chat.Attach(GetSC4AppChild(kGZWin_SC4View3DWin), false);
	}

	// Sends an event about the open city. The current city is read from the app, since not every message carries it.
	void SendCityEvent(const char* type, const char* logText)
	{
		cISC4AppPtr pApp;
		std::string name;
		std::string path;	// the city's savegame, so the launcher pushes only the city that was saved, not the neighbours the game rewrites
		if (pApp)
		{
			cISC4City* pCity = pApp->GetCity();
			name = GetCityName(pCity);
			if (pCity)
			{
				cRZBaseString savePath;
				pCity->GetCitySaveFilePath(savePath);
				path = Text::ToUtf8(savePath.ToChar());
			}
		}

		Log::Line(std::string(logText) + ": " + name);

		JsonWriter message;
		message.Add("type", type);
		message.Add("name", name);
		message.Add("path", path);
		bridge.Send(message);
	}

	void RegionLoaded()
	{
		std::string name;

		cISC4AppPtr pApp;
		if (pApp)
		{
			cISC4Region* pRegion = pApp->GetRegion();
			if (pRegion && pRegion->GetName())
			{
				name = Text::ToUtf8(pRegion->GetName()->AsIGZString()->ToChar());
			}
		}

		Log::Line("Loaded region: " + name);

		JsonWriter message;
		message.Add("type", "region_loaded");
		message.Add("name", name);
		bridge.Send(message);
	}

	void RegisterCheats()
	{
		cISC4AppPtr pApp;
		if (!pApp)
		{
			return;
		}

		cIGZCheatCodeManager* pCheatMgr = pApp->GetCheatCodeManager();
		if (!pCheatMgr)
		{
			Log::Line("Unable to get the cheat code manager, so the cheat codes are off");
			return;
		}

		// The message ID has no effect, so pass zero like the rest of the game does
		pCheatMgr->AddNotification2(this, 0);
		pCheatMgr->RegisterCheatCode(kCheatSay, cRZBaseString("say"));
		pCheatMgr->RegisterCheatCode(kCheatSC4MP, cRZBaseString("sc4mp"));

		Log::Line("Registered the cheat codes \"say\" and \"sc4mp\"");
	}

	void CheatIssued(uint32_t cheatID, cIGZString* pCheatText)
	{
		if (cheatID != kCheatSay && cheatID != kCheatSC4MP)
		{
			return;	// another plugin's or the game's cheat
		}

		// The message has the whole line that was typed, eg. "say hello everyone"
		std::string line;
		if (pCheatText)
		{
			line = Text::ToUtf8(pCheatText->ToChar());
		}

		std::string arguments = GetArguments(line);

		if (cheatID == kCheatSay)
		{
			if (arguments.empty())
			{
				chat.StartTyping();	// `say` alone opens the chat panel to type in
				return;
			}

			SendChat(arguments);
		}
		else
		{
			if (arguments == "windows")
			{
				LogRegionWindows();
			}
			else if (arguments.empty())
			{
				SendCommand("help");
			}
			else
			{
				SendCommand(arguments);
			}
		}
	}

	// Test only (`sc4mp windows`): see LogWindowTree. In a guard, since the game's windows are walked through many calls.
	void LogRegionWindows()
	{
		cIGZWin* pScreen = GetSC4AppChild(kGZWin_SC4WinRegionScreen);
		if (!pScreen)
		{
			Log::Line("Windows: no region screen");
			return;
		}

		auto logAll = [&]()
		{
			std::set<cIGZWin*> seen;
			Log::Line("Windows in the region screen:");
			LogWindowTree(pScreen, 0, pScreen->GetL(), pScreen->GetT(), seen);
			LogRegionCities();
		};
		CrashGuard::Call("listing the region screen's windows", logAll);
	}

	void SendChat(const std::string& text)
	{
		Log::Line("Chat: " + text);

		JsonWriter message;
		message.Add("type", "chat");
		message.Add("message", text);
		bridge.Send(message);
	}

	void SendCommand(const std::string& command)
	{
		Log::Line("Command: " + command);

		JsonWriter message;
		message.Add("type", "command");
		message.Add("command", command);
		bridge.Send(message);
	}

	// Returns one of the game's top windows, eg. the region screen, or nullptr if it doesn't exist right now
	static cIGZWin* GetSC4AppChild(uint32_t id)
	{
		cISC4AppPtr pApp;
		if (!pApp)
		{
			return nullptr;
		}

		cIGZWin* pMainWin = pApp->GetMainWindow();

		cIGZWin* pSC4AppWin = nullptr;
		if (pMainWin)
		{
			pSC4AppWin = pMainWin->GetChildWindowFromID(kGZWin_WinSC4App);
		}

		cIGZWin* pChild = nullptr;
		if (pSC4AppWin)
		{
			pChild = pSC4AppWin->GetChildWindowFromID(id);
		}

		if (!pChild)
		{
			Log::Line("Unable to find the game's window for the chat panel");
		}

		return pChild;
	}

	// Returns what was typed after the cheat code, without surrounding spaces
	static std::string GetArguments(const std::string& line)
	{
		size_t start = line.find(' ');
		if (start == std::string::npos)
		{
			return std::string();
		}

		start = line.find_first_not_of(' ', start);
		if (start == std::string::npos)
		{
			return std::string();
		}

		size_t end = line.find_last_not_of(' ');
		return line.substr(start, end - start + 1);
	}

	static std::string GetCityName(cISC4City* pCity)
	{
		if (!pCity)
		{
			return std::string();
		}

		cRZBaseString name;
		pCity->GetCityName(name);
		return Text::ToUtf8(name.ToChar());
	}

	// Declared first, so they outlive the bridge, which may still be posting to them
	ChatPanel chat;
	GuardDialog guard;
	Bridge bridge;
};

// This method is required for the game to create an instance of our director.

cRZCOMDllDirector* RZGetCOMDllDirector() {
	static SC4MPDirector sDirector;
	return &sDirector;
}
