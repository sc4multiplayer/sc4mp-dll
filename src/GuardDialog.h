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

// A warning shown when the player opens a city that belongs to another mayor, so they know before playing that their
// saves won't be kept. The launcher decides (it knows who owns each tile) and sends a `guard` message after `city_loaded`.
// "Back to region" exits to the region view without saving, and "Look around" closes the warning.
//
// The window is made by the game from the UI script in ui/GuardDialog.ui, like the chat panel.
// Only the Post functions may be called from another thread: what they post is handled on the next frame (OnTick), on the game thread.
class GuardDialog final : public cRZBaseSystemService, private cIGZWinProc
{
public:
	using ParentFunction = std::function<cIGZWin*()>;
	using SyncedFunction = std::function<void(const std::string& hashcode)>;
	using AutosavingFunction = std::function<void()>;
	using MeltdownFunction = std::function<void()>;
	using DisasterFunction = std::function<void(const std::string& disaster)>;

	GuardDialog();

	// Starts updating every frame. `getParent` returns the city view's window, which the warning is shown in.
	void Start(ParentFunction getParent);

	// Called on the game thread with what `PostSynced` posted, once everything posted before it has been done
	void SetSyncedHandler(SyncedFunction handler);

	// Called on the game thread when a nuclear power plant explodes in the open city (see `ReportMeltdown`)
	void SetMeltdownHandler(MeltdownFunction handler);

	// A nuclear power plant exploded in the open city: the advice script's trigger for the game's own explosion advice says so. On the
	// game thread.
	void ReportMeltdown();

	// Called on the game thread when a disaster starts in the open city (see `CheckDisasters`)
	void SetDisasterHandler(DisasterFunction handler);

	static constexpr size_t kDisasterCount = 8;	// the disasters the other mayors hear about (kDisasters in GuardDialog.cpp)

	void Stop();

	// Called on the game thread just before the city is autosaved, so the player can be told why the game pauses for a moment
	void SetAutosavingHandler(AutosavingFunction handler);

	// Shows the warning for the city saved at `path`, if it's still the open city by then. Safe to call from any thread.
	void Post(const std::string& owner, const std::string& city, const std::string& path);

	// Keeps the launcher's list of cities that belong to other mayors, cleared by `reset`. Safe to call from any thread.
	void PostClaim(bool reset, const std::string& owner, const std::string& city, const std::string& path);

	// Sets the mayor name of the city saved at `path` to `mayor` on the next frame, if it's still the open city, when the
	// launcher says the player is taking it over. It isn't saved here: the game writes it with the player's next save.
	// Safe to call from any thread.
	void PostTakeover(const std::string& path, const std::string& mayor);

	// Builds the open city's end of the connections its neighbour at tile `x`, `z` has to it, on the next frame, if the city
	// saved at `path` is still the open one, when the launcher says that neighbour's savegame changed with new connections to
	// it. Then the advisor in `advice` tells the player, or, without one, a notice does. Safe to call from any thread.
	void PostNeighborConnections(const std::string& path, int32_t x, int32_t z, const std::string& title, const std::string& text, const Bridge::NeighborAdvice& advice);

	// Adds the deals the open city's neighbour at tile `x`, `z` made with it, and cancels those it cancelled, on the next frame, if the
	// city saved at `path` is still the open one. Then the utilities advisor tells the player. Safe to call from any thread.
	void PostNeighborDeals(const std::string& path, int32_t x, int32_t z, const std::string& title, const std::string& text, const Bridge::NeighborDeals& deals);

	// Brings up the environment advisor on the next frame about a nuclear power plant that exploded in `mayor`'s city `city`. Safe
	// to call from any thread.
	void PostNeighborMeltdown(const std::string& mayor, const std::string& city);
	void PostNeighborDisaster(const std::string& mayor, const std::string& city, const std::string& disaster, const std::string& text);

	// Enacts the Nuclear Free Zone ordinance in the open city (the meltdown advice's link). Called on the game thread.
	void DeclareNuclearFreeZone();

	// Reloads the city at tile `x`, `z` from its savegame on the next frame, if the city saved at `path` is still the open one, when the
	// launcher replaced it, so the open city sees what changed there (eg. power to spare for a deal) without being loaded again. Safe to
	// call from any thread.
	void PostNeighborSaved(const std::string& path, int32_t x, int32_t z);

	// Calls the synced handler with `hashcode` on the next frame, after what was posted before it (eg. a neighbour's connections and
	// deals), so the launcher knows whether the game had them when it next saves. Safe to call from any thread.
	void PostSynced(const std::string& hashcode);

	// Removes the open city's end of connections its neighbour at tile `x`, `z` removed, on the next frame, if the city saved at `path`
	// is still the open one. Safe to call from any thread.
	void PostNeighborConnectionsRemoved(const std::string& path, int32_t x, int32_t z, const std::vector<Bridge::Connection>& connections);

	// Cancels the deals the last new deal advice was about (its Decline link). Called on the game thread.
	void DeclineNeighborDeals();

	// Calls `function`, and if it faults, logs it, tells the player that SC4MP skipped `what`, and returns false instead of letting
	// the game crash. On the game thread only.
	template <typename Function>
	bool GuardedCall(const char* what, Function& function);

	// Asks the player whether to claim the city saved at `path`, if it's still the open city by then (see `Warning`). Safe to call from any thread.
	void PostClaimPrompt(const std::string& path, const std::string& title, const std::string& text, int32_t minutes);

	// Saves the city saved at `path` every `minutes` minutes (0 for never), while it's the open city, and on the next frame
	// with `now`, without the game's save notice, when the launcher says it's the player's. Safe to call from any thread.
	void PostAutosave(const std::string& path, int32_t minutes, bool now);

	// Shows the warning right away if the city saved at `path`, which just opened, is in the launcher's list, so it
	// comes before the game's own prompts (eg. to reconcile the edges). Called on the game thread.
	void CityOpened(const std::string& path);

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
	bool PushAdvice(const std::string& key, uint32_t eventID, const std::vector<std::pair<std::string, std::string>>& globals, bool hasLocation, float x, float z);
	bool ReloadNeighbor(int32_t x, int32_t z);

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
	void WarnOfMeltdown(const std::string& mayor, const std::string& city);
	void WarnOfDisaster(const std::string& mayor, const std::string& city, const std::string& disaster, const std::string& text);
	void CheckDisasters();
	void ReportDisaster(const std::string& disaster);
	void CancelDuplicateDeals();
	void ShiftDealDates(cISC4City* pCity, cISC4NeighborDeal* pDeal);
	void RegisterAdviceCommands();
	void Autosave();
	void ShowAutosaveNotice();

public:
	// Called on the game thread when the game starts saving the open city
	void CitySaving();

	// Called on the game thread when the game has saved the open city, so the autosave notice goes once it's been read
	void CitySaved();

	// Removes the autosave notice, eg. when the city closes. On the game thread.
	void HideAutosaveNotice();

private:
	void Close();
	bool Click(uint32_t buttonID);
	void StartDragging(int32_t x, int32_t y);
	void Drag(int32_t x, int32_t y);
	void StopDragging();
	void ShowOwner(const std::string& text, int32_t spare = 0);
	void SetText(uint32_t id, const std::string& text);

	static bool IsOpenCity(const std::string& path);

	void ReloadSavedNeighbors(const std::vector<std::pair<int32_t, int32_t>>& tiles);
	void RemoveNeighborConnections(const std::vector<Bridge::Connection>& connections);
	// Whether tile `x`, `z` is in the city whose top left tile is `cityX`, `cityZ`, `size` tiles across. A deal has the tile of the
	// cell at each end of its connection, which may be any tile of a large city.
	static bool IsInCity(int32_t x, int32_t z, int32_t cityX, int32_t cityZ, int32_t size);
	static bool IsGameModal();
	static bool IsSameSavegame(const std::string& a, const std::string& b);

	ParentFunction getParent;
	SyncedFunction syncedHandler;
	AutosavingFunction autosavingHandler;
	MeltdownFunction meltdownHandler;
	DisasterFunction disasterHandler;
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
	std::vector<std::pair<std::string, std::string>> neighborMeltdowns;	// the mayor and city of each nuclear meltdown elsewhere, until the next frame
	cISC4City* disasterCity = nullptr;	// the city whose disasters are counted, to tell when another one opens
	int32_t disasterCounts[kDisasterCount] = {};	// how many of each disaster were under way in it at the last frame
	std::vector<std::vector<std::string>> neighborDisasters;	// the mayor, city, disaster and its name of each disaster elsewhere, until the next frame
	std::string savedNeighborsPath;	// the open city, and the cities in its region whose savegames were replaced, until the next frame
	std::vector<std::pair<int32_t, int32_t>> savedNeighborTiles;
	std::string removedConnectionsPath;	// the open city, and its end of connections its neighbours removed, until the next frame
	std::vector<Bridge::Connection> removedConnections;
	std::vector<std::string> syncedHashcodes;	// until the next frame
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

	std::string renamedPath;	// the open city's savegame, if its mayor name was set, so it's set once per open

	std::string warnedPath;	// the open city's savegame, if it was warned about, so the launcher's own check doesn't warn again
	ULONGLONG openedTime = 0;	// when the city opened
	bool waitingForGame = false;	// the warning is hidden until the game's own dialog is answered
	bool uiHidden = false;	// hidden with the game's UI
	ULONGLONG lastUICheck = 0;
};
