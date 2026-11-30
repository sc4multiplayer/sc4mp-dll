#pragma once
#include "cIGZWinProc.h"
#include "cRZBaseSystemService.h"

#include <cstdint>
#include <functional>
#include <deque>
#include <mutex>
#include <vector>
#include <optional>
#include <string>
#include <Windows.h>

class cIGZWin;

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
	using AutosavingFunction = std::function<void()>;

	GuardDialog();

	// Starts updating every frame. `getParent` returns the city view's window, which the warning is shown in.
	void Start(ParentFunction getParent);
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

	// Asks the player whether to claim the city saved at `path`, if it's still the open city by then (see `Warning`). Safe to call from any thread.
	void PostClaimPrompt(const std::string& path, const std::string& title, const std::string& text, int32_t minutes);

	// Saves the city saved at `path` every `minutes` minutes of play (0 for never), while it's the open city, and on the next frame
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
		// claimed, it's saved right away, then every `minutes` minutes of play (0 for never)
		bool claimPrompt = false;
		int32_t minutes = 0;
	};

	bool DoWinProcMessage(cIGZWin* pWin, cGZMessage& msg) override;
	bool DoWinMsg(cIGZWin* pWin, uint32_t dwMessageID, uint32_t data1, uint32_t data2, uint32_t data3) override;

	void Show(const Warning& warning);
	void TakeOver(const std::string& path, const std::string& mayor);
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
	static bool IsGameModal();
	static bool IsSameSavegame(const std::string& a, const std::string& b);

	ParentFunction getParent;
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
	std::optional<std::string> postedAutosavePath;	// what the launcher said about autosaving, until the next frame
	int32_t postedAutosaveMinutes = 0;
	bool postedAutosaveNow = false;

	std::string autosavePath;	// the city autosaved, while it's the open city
	ULONGLONG autosaveInterval = 0;	// in milliseconds of play, 0 for never
	ULONGLONG autosavePlayed = 0;	// milliseconds the city was played (not paused) since it was last autosaved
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
