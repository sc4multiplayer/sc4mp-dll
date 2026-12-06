#pragma once
#include "Bridge.h"
#include "cIGZWinProc.h"
#include "cRZBaseSystemService.h"

#include <cstdint>
#include <functional>
#include <map>
#include <deque>
#include <mutex>
#include <utility>
#include <vector>
#include <optional>
#include <string>
#include <Windows.h>

class cIGZWin;
class cISC4City;
class cISC4NeighborDeal;

// Everything SC4MP does inside the open city on the launcher's behalf. It started as the "belongs to another mayor" warning and
// grew to hold the other jobs that need the game's windows or the open city. Its jobs, and why each one exists:
//
// - Claimed city warning: tells the player, before they play, that the city belongs to another mayor and their saves won't be
//   kept. The launcher decides, since it knows who owns each tile. "Back to region" leaves without saving; "Look around" closes it.
// - Claim prompt: asks the player whether to claim a city whose last mayor's claim ran out, so nobody takes a city by accident.
// - Takeover: puts the player's name on a city they are taking over, so the region view and the server show the new mayor.
// - Launcher alerts: shows the launcher's messages (eg. a save the server refused) in game, one at a time, so the player sees
//   them without switching to the launcher.
// - Neighbour sync, so the open city sees what other mayors changed next door without being closed and opened again:
//   - Reloading neighbours: reads a neighbour's new savegame into the region, so the game knows its new buildings and connections.
//   - Building connections: builds the open city's side of the roads, rail, pipes and power lines a neighbour brought to the border.
//   - Removing connections: removes the open city's side of the ones a neighbour took away.
//   - Adding and cancelling deals: copies the deals a neighbour made with the open city, and cancels the ones it cancelled.
//   - Advisor advice and Decline: the game's advisors tell the player what changed, like the game's own advice. The Decline link
//     cancels the deals the latest advice was about, so the player stays in control of their budget.
//   - Regional demand: has the game count the reloaded neighbours' population and jobs in the open city's demand again, as it does
//     when the city opens, since it doesn't notice by itself that a neighbour was reloaded.
//   - Synced: tells the launcher once the game has everything that came with the server's copy of the city, so the server
//     doesn't throw away changes the game never got.
// - Region view refresh: reads again the cities other mayors save while the player is in the region view, and draws their
//   pictures again, so their tiles show their new name, population and picture without the region being opened again.
// - Autosave and its notice: saves the city every few minutes while it's the player's, so their work reaches the server even if
//   they forget to save. A notice is shown first, because the game freezes for a moment while it saves. It waits while one of
//   the game's dialogs is open or a disaster is going on, because the game can't save then.
// - Region refresh notice: shows how far the launcher's region refresh is, inside the game, so the player knows why it's busy.
// - Playing now: a small mayor badge over each city another player has open right now, in the region view, so players can see
//   where the others are playing (eg. who they could trade with, or that the city next to theirs is changing right now).
// - Guarded calls: each job above that calls into the game's own code runs in a guard, so a fault there skips that one job and
//   tells the player, instead of crashing the game.
//
// The windows are made by the game from the UI scripts in ui/ (GuardDialog.ui, AlertDialog.ui, ClaimDialog.ui, AutosaveDialog.ui,
// RefreshDialog.ui, PlayingIcon.ui), like the chat panel.
//
// Threads: the Post functions may be called from any thread (the launcher's messages arrive on the bridge thread). They only
// store what they're given. Everything else runs on the game thread, mostly in OnTick on the next frame, because the game's
// windows and the city must only be touched from there.
class GuardDialog final : public cRZBaseSystemService, private cIGZWinProc
{
public:
	using ParentFunction = std::function<cIGZWin*()>;
	using RegionScreenFunction = std::function<cIGZWin*()>;
	using SyncedFunction = std::function<void(const std::string& hashcode)>;
	using AutosavingFunction = std::function<void()>;

	GuardDialog();

	// Starts updating every frame. `getParent` returns the window the dialogs and notices are shown in: the city view while a
	// city is shown, or the region screen otherwise (eg. for an alert that comes after leaving the city).
	void Start(ParentFunction getParent);
	void Stop();

	// Called on the game thread with what `PostSynced` posted, once everything posted before it has been done
	void SetSyncedHandler(SyncedFunction handler);

	// Called on the game thread to find the region screen, the window the region view is drawn in, or nullptr when it isn't there
	// (eg. while a city is open). Set it before Start().
	void SetRegionScreenFunction(RegionScreenFunction function);

	// Called on the game thread just before the city is autosaved, so the player can be told why the game pauses for a moment
	void SetAutosavingHandler(AutosavingFunction handler);

	// Shows the warning for the city saved at `path`, if it's still the open city by then. Safe to call from any thread.
	void Post(const std::string& owner, const std::string& city, const std::string& path);

	// Keeps the launcher's list of cities that belong to other mayors, cleared by `reset`. Safe to call from any thread.
	void PostClaim(bool reset, const std::string& owner, const std::string& city, const std::string& path);

	// Asks the player whether to claim the city saved at `path`, if it's still the open city by then (see `Warning`). Safe to call from any thread.
	void PostClaimPrompt(const std::string& path, const std::string& title, const std::string& text, int32_t minutes);

	// Used when the launcher says the player is taking over the city saved at `path`. On the next frame, if it's still the open
	// city, its mayor name is set to `mayor`. It isn't saved here: the game writes it with the player's next save.
	// Safe to call from any thread.
	void PostTakeover(const std::string& path, const std::string& mayor);

	// Used when the launcher says the savegame of the neighbour at tile `x`, `z` changed and has new connections to the open city.
	// On the next frame, if the city saved at `path` is still the open one, the open city's side of those connections is built.
	// Then the advisor in `advice` tells the player. Without an advisor, a notice does. Safe to call from any thread.
	void PostNeighborConnections(const std::string& path, int32_t x, int32_t z, const std::string& title, const std::string& text, const Bridge::NeighborAdvice& advice);

	// Used when the neighbour at tile `x`, `z` made new deals with the open city or cancelled some. On the next frame, if the city
	// saved at `path` is still the open one, the new deals are added and the cancelled ones are cancelled here too. Then the
	// utilities advisor tells the player. Safe to call from any thread.
	void PostNeighborDeals(const std::string& path, int32_t x, int32_t z, const std::string& title, const std::string& text, const Bridge::NeighborDeals& deals);

	// Used when the launcher replaced the savegame of the city at tile `x`, `z`. On the next frame, if the city saved at `path` is
	// still the open one, that city is read again from its savegame. This lets the open city see what changed there (eg. power to
	// spare for a deal) without being loaded again. Safe to call from any thread.
	void PostNeighborSaved(const std::string& path, int32_t x, int32_t z);

	// Used when the launcher replaced the savegame of the city at tile `x`, `z` in `region` (its folder's name) while no city was open.
	// On the next frame, if the game is still in that region's view, the city is read again from its savegame and its picture is drawn
	// again, so its tile shows what changed (see RefreshRegionCity). Safe to call from any thread.
	void PostRegionCitySaved(const std::string& region, int32_t x, int32_t z);

	// Calls the synced handler with `hashcode` on the next frame. It runs after everything posted before it (eg. a neighbour's
	// connections and deals), so the launcher learns whether the game really got them before it next saves. Safe to call from any thread.
	void PostSynced(const std::string& hashcode);

	// Used when the neighbour at tile `x`, `z` removed connections to the open city. On the next frame, if the city saved at `path`
	// is still the open one, the open city's side of them is removed too. Safe to call from any thread.
	void PostNeighborConnectionsRemoved(const std::string& path, int32_t x, int32_t z, const std::vector<Bridge::Connection>& connections);

	// Cancels the deals the last new deal advice was about (its Decline link). Called on the game thread.
	void DeclineNeighborDeals();

	// Calls `function`, and if it faults, logs it, tells the player that SC4MP skipped `what`, and returns false instead of letting
	// the game crash. On the game thread only.
	template <typename Function>
	bool GuardedCall(const char* what, Function& function);

	// Used when the launcher says the city saved at `path` is the player's. While it's the open city, it's saved every `minutes`
	// minutes (0 for never). With `now`, it's also saved on the next frame. Our own notice is shown instead of the game's.
	// Safe to call from any thread.
	void PostAutosave(const std::string& path, int32_t minutes, bool now);

	// Called when the city saved at `path` has just opened. If it's in the launcher's list of other mayors' cities, the warning
	// is shown right away, so it comes before the game's own prompts (eg. to reconcile the edges). Called on the game thread.
	void CityOpened(const std::string& path);

	// Called on the game thread when the game starts saving the open city
	void CitySaving();

	// Called on the game thread when the game has saved the open city, so the autosave notice goes once it's been read
	void CitySaved();

	// Removes the autosave notice, eg. when the city closes. On the game thread.
	void HideAutosaveNotice();

	// Shows how far the launcher's region refresh is, in a notice like the launcher's refresh window but inside the game. `text`
	// is the message and `percent` fills the bar (0 to 100, or -1 for no bar). An empty `text` removes it. Safe to call from any thread.
	void PostRefresh(const std::string& text, int32_t percent);

	// Removes the refresh notice, eg. when the city or region it's shown in closes. The game frees that view's window then, and the
	// notice must not be left attached to it. The next word from the launcher shows it again in whichever view is open.
	// On the game thread.
	void HideRefreshNotice();

	// Keeps the launcher's list of cities other players have open right now, cleared by `reset`, for the playing now icons.
	// Safe to call from any thread.
	void PostPlaying(bool reset, const std::string& region, int32_t x, int32_t z, bool idle);

	// Shows the playing now icons in the region view, inside `pRegionScreen`, for the cities in the launcher's list that are in the
	// region shown, and keeps them up to date until HidePlayingNow. On the game thread.
	void ShowPlayingNow(cIGZWin* pRegionScreen);

	// Removes the playing now icons, eg. when a city opens or the region closes. The game frees the region view then, and the icons
	// must not be left in it. On the game thread.
	void HidePlayingNow();

	// Shows one of the launcher's alerts (eg. "Save push failed! City already claimed.") in a dialog like the warning's,
	// one at a time. Safe to call from any thread.
	void PostAlert(const std::string& title, const std::string& text);

	// Removes the warning, eg. when the city closes
	void Detach();

	bool QueryInterface(uint32_t riid, void** ppvObj) override;
	uint32_t AddRef() override;
	uint32_t Release() override;

	bool Init() override;
	bool Shutdown() override;
	bool OnTick(uint32_t unknown1) override;

private:
	struct Warning
	{
		std::string owner;
		std::string city;
		std::string path;

		// Or one of the launcher's alerts (eg. a save that failed), shown in the same kind of dialog with an OK button
		bool alert = false;
		std::string title;
		std::string text;

		// Or the prompt to claim the open city, whose last mayor's claim expired, in the same kind of dialog with "Claim it" and "Not now":
		// claimed, it's saved right away, then every `minutes` minutes (0 for never)
		bool claimPrompt = false;
		int32_t minutes = 0;
	};

	bool DoWinProcMessage(cIGZWin* pWin, cGZMessage& msg) override;
	bool DoWinMsg(cIGZWin* pWin, uint32_t dwMessageID, uint32_t data1, uint32_t data2, uint32_t data3) override;

	void Show(const Warning& warning);
	void TakeOver(const std::string& path, const std::string& mayor);
	void BuildNeighborConnections(const std::string& path, const std::vector<std::pair<int32_t, int32_t>>& tiles, const std::string& title, const std::string& text, const std::vector<Bridge::NeighborAdvice>& advices);
	bool ShowNeighborAdvice(const Bridge::NeighborAdvice& advice);
	bool PushAdvice(const std::string& key, uint32_t eventID, const std::vector<std::pair<std::string, std::string>>& globals, bool hasLocation, float x, float z, bool* pShown = nullptr);
	bool ReloadNeighbor(int32_t x, int32_t z);
	void ReloadSavedNeighbors(const std::vector<std::pair<int32_t, int32_t>>& tiles);

	// A city whose savegame the launcher replaced while no city was open: its region's folder name and its tile
	struct SavedRegionCity
	{
		std::string region;
		int32_t x = 0;
		int32_t z = 0;
	};
	void RefreshRegionCity(const SavedRegionCity& city);
	void RemoveNeighborConnections(const std::vector<Bridge::Connection>& connections);
	void CountRegionalDemand(bool connectionsChanged);
	void CheckRegionalDemand();

	struct PendingDeals
	{
		std::string path;
		int32_t x = 0;
		int32_t z = 0;
		std::string title;
		std::string text;
		Bridge::NeighborDeals deals;
	};
	void ApplyNeighborDeals(const PendingDeals& pending);
	void CancelDuplicateDeals();
	void ShiftDealDates(cISC4City* pCity, cISC4NeighborDeal* pDeal);
	void RegisterAdviceCommands();
	void Autosave();
	void ShowAutosaveNotice();
	void ShowRefreshNotice(const std::string& text, int32_t percent);
	// A city another player has open right now, as the launcher sent it: its region's folder name, one of its tiles, and whether
	// its mayor is idle
	struct PlayingCity
	{
		std::string region;
		int32_t x = 0;
		int32_t z = 0;
		bool idle = false;
	};

	// A playing now icon, the point on the region view's map that its bottom middle goes on, before the view is scrolled, and
	// whether it's drawn faded, since every mayor in its city is idle
	struct PlayingIcon
	{
		cIGZWin* pWin = nullptr;
		float mapX = 0;
		float mapY = 0;
		bool idle = false;
	};

	void MakePlayingIcons(const std::vector<PlayingCity>& cities);
	void PlacePlayingIcons();
	void RemovePlayingIcons();
	void Close();
	bool Click(uint32_t buttonID);
	void StartDragging(int32_t x, int32_t y);
	void Drag(int32_t x, int32_t y);
	void StopDragging();
	void ShowOwner(const std::string& text, int32_t spare = 0);
	void SetText(uint32_t id, const std::string& text);

	static bool IsOpenCity(const std::string& path);

	// Whether tile `x`, `z` is in the city whose top left tile is `cityX`, `cityZ`, `size` tiles across. A deal has the tile of the
	// cell at each end of its connection, which may be any tile of a large city.
	static bool IsInCity(int32_t x, int32_t z, int32_t cityX, int32_t cityZ, int32_t size);
	static bool IsGameModal();
	static bool IsSameSavegame(const std::string& a, const std::string& b);

	ParentFunction getParent;
	RegionScreenFunction getRegionScreen;
	SyncedFunction syncedHandler;
	AutosavingFunction autosavingHandler;
	bool started = false;
	bool closeRequested = false;	// a button was clicked; the warning is removed on the next frame, outside the click
	bool exitRequested = false;	// "Back to region" was clicked; the game is asked on the next frame, outside the click

	cIGZWin* pParent = nullptr;
	cIGZWin* pWin = nullptr;	// the warning, while it's shown
	bool dragging = false;
	int32_t dragX = 0;	// where the warning was grabbed, from its top left corner
	int32_t dragY = 0;

	std::mutex inboxMutex;
	std::optional<Warning> pendingWarning;
	std::deque<Warning> alerts;	// waiting to be shown, one at a time
	std::optional<Warning> shownAlert;	// the alert shown, if any
	std::optional<Warning> shownClaimPrompt;	// the prompt to claim the open city, if it's shown
	std::vector<Warning> claims;	// the launcher's list of cities that belong to other mayors
	std::string takeoverPath;	// the city the launcher said the player is taking over, until the next frame
	std::string takeoverMayor;
	std::string neighborConnectionsPath;	// the open city, and the neighbours whose savegames have new connections to it, until the next frame
	std::vector<std::pair<int32_t, int32_t>> neighborConnectionTiles;
	std::string neighborConnectionsTitle;	// the notice shown once they're built
	std::string neighborConnectionsText;
	std::vector<Bridge::NeighborAdvice> neighborAdvices;	// what the advisors say once they're built
	std::vector<PendingDeals> neighborDeals;	// neighbours' new and cancelled deals, until the next frame
	std::string savedNeighborsPath;	// the open city, and the cities in its region whose savegames were replaced, until the next frame
	std::vector<std::pair<int32_t, int32_t>> savedNeighborTiles;
	std::vector<SavedRegionCity> savedRegionCities;	// cities saved by other mayors while no city was open, until the region view is refreshed
	std::string removedConnectionsPath;	// the open city, and its end of connections its neighbours removed, until the next frame
	std::vector<Bridge::Connection> removedConnections;
	std::vector<std::string> syncedHashcodes;	// until the next frame
	std::map<std::pair<int32_t, int32_t>, bool> reloadedNeighbors;	// the neighbours reloaded this frame, and whether it worked
	std::string regionalDemandCheckPath;	// the open city, and its regional demand by kind right after the reloaded neighbours were
	std::map<uint32_t, float> regionalDemandToCheck;	// counted, until the next frame checks the game didn't count them again (see CheckRegionalDemand)
	bool syncFailed = false;	// something posted before the next synced hashcode failed or was skipped, so the game doesn't have all of it
	std::map<std::string, ULONGLONG> lastAdviceTimes;	// when each kind of advice was last shown
	std::vector<int32_t> declinableDeals;	// the deals the last new deal advice was about, and the neighbour they're with
	int32_t declinableDealsX = 0;
	int32_t declinableDealsZ = 0;
	int32_t declinableDealsSize = 1;
	void* registeredAdvisorSystem = nullptr;	// the advisor system the advice script's command was added to
	std::optional<std::string> postedAutosavePath;	// what the launcher said about autosaving, until the next frame
	int32_t postedAutosaveMinutes = 0;
	bool postedAutosaveNow = false;

	std::string autosavePath;	// the city autosaved, while it's the open city
	ULONGLONG autosaveInterval = 0;	// in milliseconds, 0 for never
	ULONGLONG autosavePlayed = 0;	// milliseconds the city was open (paused or not) since it was last saved
	ULONGLONG autosaveLastTick = 0;
	bool autosaveNow = false;
	ULONGLONG autosaveSaveAt = 0;	// when to save, once the notice is drawn
	bool autosaveSaving = false;	// the game is saving the city for the autosave
	ULONGLONG autosaveRequestedAt = 0;	// when the game was asked to save it, until it starts
	cIGZWin* pAutosaveWin = nullptr;	// the notice, while it's shown
	cIGZWin* pAutosaveParent = nullptr;
	ULONGLONG autosaveNoticeShown = 0;
	ULONGLONG autosaveNoticeHideAt = 0;

	std::optional<std::pair<std::string, int32_t>> postedRefresh;	// what the launcher said about its region refresh, until the next frame
	cIGZWin* pRefreshWin = nullptr;	// the refresh notice, while it's shown
	cIGZWin* pRefreshParent = nullptr;
	ULONGLONG refreshUpdated = 0;	// when the launcher last said how far the refresh is

	std::vector<PlayingCity> postedPlaying;	// the launcher's list of cities other players have open, as it comes in
	bool postedPlayingChanged = false;	// the list changed (or the region view opened), so the icons are made again on the next frame
	cIGZWin* pPlayingScreen = nullptr;	// the region screen, whose scrolling the icons follow, while they're shown
	cIGZWin* pPlayingView = nullptr;	// the region view inside it, which the icons are in
	std::vector<PlayingIcon> playingIcons;

	std::string renamedPath;	// the open city's savegame, if its mayor name was set, so it's set once per open

	std::string warnedPath;	// the open city's savegame, if it was warned about, so the launcher's own check doesn't warn again
	ULONGLONG openedTime = 0;	// when the city opened
	bool waitingForGame = false;	// the warning is hidden until the game's own dialog is answered
	bool uiHidden = false;	// hidden with the game's UI
	ULONGLONG lastUICheck = 0;
};
