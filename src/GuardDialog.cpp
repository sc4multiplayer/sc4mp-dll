#include "GuardDialog.h"
#include "ChatPanel.h"
#include "GZWinInterfaces.h"
#include "CrashGuard.h"
#include "Log.h"
#include "Text.h"

#include "cGZMessage.h"
#include "cGZPersistResourceKey.h"
#include "cIGZCOM.h"
#include "cIGZFrameWork.h"
#include "cIGZWin.h"
#include "cIGZWinMgr.h"
#include "cISC4AdviceSubject.h"
#include "cISC4AdvisorSystem.h"
#include "cISC4App.h"
#include "cISC4City.h"
#include "cISC4DisasterLayer.h"
#include "cISC4DisasterManager.h"
#include "cISC4DisasterInstance.h"
#include "cISC4OrdinanceSimulator.h"
#include "cISCLua.h"
#include "SCLuaUtil.h"
#include "cISC4Simulator.h"
#include "cIGZDate.h"
#include "NeighborDeals.h"
#include "cISC4Region.h"
#include "cISC4RegionalCity.h"
#include "cIGZMessageServer2.h"
#include "cRZMessage2Standard.h"
#include "cRZAutoRefCount.h"
#include "cRZBaseString.h"
#include "cRZCOMDllDirector.h"
#include "GZServPtrs.h"
#include "SC4UI.h"

#include <algorithm>
#include <cctype>
#include <iterator>
#include <list>
#include <map>
#include <vector>

// Sent by Reconcile Edges when it's done (per a decompilation of the Mac build). With the third value set, the open city's regional city builds
// its end of every connection its neighbours have to it.
static constexpr uint32_t kSC4MessageRegionalCityChanged = 0xCA63D517;

// The advice script's events (ui/NeighborAdvice.lua), one per kind of network, for a neighbour's new connections (transportation is for
// launchers that don't tell them apart). Random IDs, which must not be used by the game or any other plugin.
static constexpr uint32_t kNeighborConnectionTransportationEvent = 0xB65DD15D;
static constexpr uint32_t kNeighborConnectionRoadEvent = 0x6142670A;
static constexpr uint32_t kNeighborConnectionHighwayEvent = 0xD9C12530;
static constexpr uint32_t kNeighborConnectionRailEvent = 0x8BC0E620;
static constexpr uint32_t kNeighborConnectionSubwayEvent = 0xF391C64B;
static constexpr uint32_t kNeighborConnectionMonorailEvent = 0xD829A607;
static constexpr uint32_t kNeighborConnectionPowerEvent = 0x517687C4;
static constexpr uint32_t kNeighborConnectionWaterEvent = 0x5057EB73;
static constexpr uint32_t kNeighborDealAddedEvent = 0xD3890566;
static constexpr uint32_t kNeighborDealRemovedEvent = 0x53882D46;
static constexpr uint32_t kNeighborMeltdownEvent = 0x66C28069;	// ui/NeighborAdvice.lua: a nuclear power plant exploded in another mayor's city
static constexpr uint32_t kNeighborDisasterEvent = 0x36B25683;	// ui/NeighborAdvice.lua: a disaster started in another mayor's city in the region

// The disasters that the other mayors hear about, and the IDs of their disaster managers (the advice scripts' disaster_ids). The game's
// disaster events don't reach the advice scripts or a DLL for disasters the player starts, so the managers are watched instead.
struct Disaster
{
	const char* name;
	uint32_t id;
};
static constexpr Disaster kDisasters[] = {
	{ "fire", 0x621CDA33 },
	{ "tornado", 0x02963821 },
	{ "earthquake", 0x42963812 },
	{ "volcano", 0xC4C90997 },
	{ "meteor", 0x6A6D0EE7 },
	{ "ufo", 0xE2963828 },
	{ "robot", 0xCA9C3DA7 },
	{ "riot", 0xCA380B06 },
};
static_assert(sizeof(kDisasters) / sizeof(kDisasters[0]) == GuardDialog::kDisasterCount, "A count for each disaster");
static constexpr uint32_t kNuclearFreeZoneOrdinance = 0xE0D0722E;	// the game's Nuclear Free Zone ordinance (ordinance_ids.ORDINANCE_NUKEFREE in its advice scripts)

// How long each kind of advice waits before it's shown again, so a neighbour saving again and again doesn't keep bringing up advisors
static constexpr ULONGLONG kAdviceCooldown = 2 * 60 * 1000;

// The game's advice subject, which is where an advice's links jump to (its class and interface, from the game's own code)
static constexpr uint32_t kSC4AdviceSubjectClassID = 0x6A26D049;
static constexpr uint32_t kSC4AdviceSubjectIID = 0x6A26D050;

// A random ID, which must not be used by any other plugin
static constexpr uint32_t kGuardDialogServiceID = 0x7B3E9AC0;

// The UI script in ui/GuardDialog.ui (packed into sc4mp-dll-ui.dat by tools/make-ui-dat.py) and its window IDs
static constexpr uint32_t kDialogGroup = 0xC0E6A1C5;
static constexpr uint32_t kDialogInstance = 0x5D2C7E43;
static constexpr uint32_t kAlertInstance = 0x5D2C7E44;	// ui/AlertDialog.ui: the same dialog with one OK button, for the launcher's alerts
static constexpr uint32_t kTitleID = 0x7B3E9AC3;
static constexpr uint32_t kClaimInstance = 0x5D2C7E46;	// ui/ClaimDialog.ui: the same dialog with "Claim it" and "Not now", for the prompt to claim the open city
static constexpr uint32_t kAutosaveInstance = 0x5D2C7E45;	// ui/AutosaveDialog.ui: the notice shown while the city is autosaved
static constexpr uint32_t kAutosaveID = 0x7B3E9AE1;
static constexpr ULONGLONG kAutosaveNoticeLead = 300;	// milliseconds the notice is up before the game pauses to save, so it's drawn first
static constexpr ULONGLONG kAutosaveNoticeMinimum = 2000;	// milliseconds the notice stays up at least, so it can be read
static constexpr ULONGLONG kAutosaveNoticeMaximum = 60000;	// milliseconds it stays up at most, if the game never says it saved
static constexpr ULONGLONG kAutosaveStartWait = 3000;	// milliseconds the game has to start saving once asked, or it isn't saving (eg. saving is disabled)
static constexpr uint32_t kDialogID = 0x7B3E9AC1;
static constexpr uint32_t kSignID = 0x7B3E9ACA;
static constexpr uint32_t kBackButtonID = 0x7B3E9AC7;
static constexpr uint32_t kStayButtonID = 0x7B3E9AC9;

// "<city> belongs to <owner>." wraps onto as many of these lines as it needs, and the windows below it move down. The
// alert dialog has all of them; the warning only has the first six.
static constexpr uint32_t kOwnerLineIDs[] = { 0x7B3E9AC4, 0x7B3E9AD0, 0x7B3E9AD1, 0x7B3E9AD2, 0x7B3E9AD3, 0x7B3E9AD4, 0x7B3E9AD5, 0x7B3E9AD6, 0x7B3E9AD7, 0x7B3E9AD8 };
static constexpr uint32_t kBelowOwnerIDs[] = { 0x7B3E9AC5, 0x7B3E9AC6, kBackButtonID, kStayButtonID };
static constexpr int32_t kLineWidth = 284;	// the owner lines' text windows (in GenBodyMedium), less their gutters
static constexpr int32_t kLineHeight = 18;
static constexpr int32_t kAlertSpare = 35;	// the space the alert has below its first line (beside its sign), which its next lines use before it grows
static constexpr ULONGLONG kPromptWait = 2000;	// a dialog of the game's this soon after the city opens (eg. to reconcile the edges) is answered first
static constexpr int32_t kDealEndedFlags = 0x4 | 0x40;	// a deal that was cancelled or ran out, as the launcher reads them from savegames
static constexpr int32_t kTitleBandHeight = 34;	// the frame's title band, by which the warning is dragged
static constexpr ULONGLONG kUICheckInterval = 250;	// how often it checks whether the game's UI is hidden, like the chat panel
static constexpr size_t kMaxAlerts = 3;	// a few failures in a row are shown one after another, not piled up

// Splits text into lines that fit `width` pixels, breaking at spaces, and inside a word only if it's longer than a line
static std::vector<std::wstring> WrapToWidth(const std::wstring& text, int32_t width)
{
	std::vector<std::wstring> lines;
	std::wstring line;
	size_t start = 0;

	while (start < text.size())
	{
		size_t end = text.find(L' ', start);
		if (end == std::wstring::npos)
		{
			end = text.size();
		}
		std::wstring word = text.substr(start, end - start);
		start = end + 1;

		std::wstring joined = word;
		if (!line.empty())
		{
			joined = line + L" " + word;
		}
		if (Text::EstimateWidth(joined) <= width)
		{
			line = joined;
			continue;
		}

		if (!line.empty())
		{
			lines.push_back(line);
		}
		while (word.size() > 1 && Text::EstimateWidth(word) > width)
		{
			size_t fit = 1;
			while (fit < word.size() && Text::EstimateWidth(word.substr(0, fit + 1)) <= width)
			{
				fit++;
			}
			lines.push_back(word.substr(0, fit));
			word = word.substr(fit);
		}
		line = word;
	}

	if (!line.empty())
	{
		lines.push_back(line);
	}
	return lines;
}

// The guard dialog, for the advice script's command, which the game calls without one
static GuardDialog* spGuardDialog = nullptr;

// game.sc4mp_decline_deals(), which the new deal advice's Decline link runs
// Calls `function` in a guard, and if it faults, tells the player that SC4MP skipped it instead of letting the game crash
template <typename Function>
bool GuardDialog::GuardedCall(const char* what, Function& function)
{
	if (CrashGuard::Call(what, function))
	{
		return true;
	}
	PostAlert("SC4MP", std::string("Something went wrong while ") + what + ", so SC4MP skipped it. Your city is fine, but please send SC4MP.log (next to the SC4MP DLL) to the SC4MP team.");
	return false;
}

static int32_t DeclineNeighborDealsCommand(lua_State* pState)
{
	if (spGuardDialog)
	{
		auto decline = [&]() { spGuardDialog->DeclineNeighborDeals(); };
		spGuardDialog->GuardedCall("declining the neighbours' deals", decline);
	}
	return 0;
}

// game.sc4mp_report_meltdown(), the trigger of an advice that's never shown, for the game's nuclear power plant explosion event, since
// the game's advice events don't reach a DLL as messages. It returns nothing, so the advice's trigger is false.
static int32_t ReportMeltdownCommand(lua_State* pState)
{
	if (spGuardDialog)
	{
		auto report = [&]() { spGuardDialog->ReportMeltdown(); };
		spGuardDialog->GuardedCall("reporting the nuclear meltdown", report);
	}
	return 0;
}

// game.sc4mp_nuclear_free_zone(), which the nuclear meltdown advice's link runs
static int32_t NuclearFreeZoneCommand(lua_State* pState)
{
	if (spGuardDialog)
	{
		auto declare = [&]() { spGuardDialog->DeclareNuclearFreeZone(); };
		spGuardDialog->GuardedCall("declaring a Nuclear Free Zone", declare);
	}
	return 0;
}

GuardDialog::GuardDialog()
	: cRZBaseSystemService(kGuardDialogServiceID, 0)
{
	spGuardDialog = this;
}

void GuardDialog::Start(ParentFunction parent)
{
	if (started)
	{
		return;
	}

	getParent = std::move(parent);

	cIGZFrameWork* pFramework = RZGetFrameWork();
	if (!pFramework)
	{
		Log::Line("Unable to get the framework, so the claimed city warning is off");
		return;
	}

	// The framework only ticks running services
	SetServiceRunning(true);
	pFramework->AddSystemService(this);
	pFramework->AddToTick(this);

	started = true;
}

void GuardDialog::SetSyncedHandler(SyncedFunction handler)
{
	syncedHandler = std::move(handler);
}

void GuardDialog::Stop()
{
	if (!started)
	{
		return;
	}

	Detach();
	HideAutosaveNotice();

	cIGZFrameWork* pFramework = RZGetFrameWork();
	if (pFramework)
	{
		pFramework->RemoveFromTick(this);
		pFramework->RemoveSystemService(this);
	}

	SetServiceRunning(false);
	started = false;
}

void GuardDialog::Post(const std::string& owner, const std::string& city, const std::string& path)
{
	std::lock_guard<std::mutex> lock(inboxMutex);

	Warning warning;
	warning.owner = owner;
	warning.city = city;
	warning.path = path;
	pendingWarning = warning;
}

void GuardDialog::PostAlert(const std::string& title, const std::string& text)
{
	std::lock_guard<std::mutex> lock(inboxMutex);

	for (const Warning& queued : alerts)
	{
		if (queued.text == text)
		{
			return;	// already waiting
		}
	}
	if (alerts.size() >= kMaxAlerts)
	{
		alerts.pop_front();
	}

	Warning alert;
	alert.alert = true;
	alert.title = title;
	alert.text = text;
	alerts.push_back(alert);
}

void GuardDialog::PostClaim(bool reset, const std::string& owner, const std::string& city, const std::string& path)
{
	std::lock_guard<std::mutex> lock(inboxMutex);

	if (reset)
	{
		claims.clear();
		return;
	}

	Warning claim;
	claim.owner = owner;
	claim.city = city;
	claim.path = path;
	claims.push_back(claim);
}

void GuardDialog::PostTakeover(const std::string& path, const std::string& mayor)
{
	std::lock_guard<std::mutex> lock(inboxMutex);

	takeoverPath = path;
	takeoverMayor = mayor;
}

void GuardDialog::PostNeighborConnections(const std::string& path, int32_t x, int32_t z, const std::string& title, const std::string& text, const Bridge::NeighborAdvice& advice)
{
	std::lock_guard<std::mutex> lock(inboxMutex);

	if (path != neighborConnectionsPath)
	{
		neighborConnectionTiles.clear();
		neighborConnectionsText.clear();
		neighborAdvices.clear();
	}
	neighborConnectionsPath = path;
	if (std::find(neighborConnectionTiles.begin(), neighborConnectionTiles.end(), std::make_pair(x, z)) == neighborConnectionTiles.end())
	{
		neighborConnectionTiles.emplace_back(x, z);	// the launcher sends a message per advisor, so the same neighbour can come more than once
	}
	neighborAdvices.push_back(advice);
	neighborConnectionsTitle = title;
	if (!text.empty())
	{
		if (!neighborConnectionsText.empty())
		{
			neighborConnectionsText += "\n\n";
		}
		neighborConnectionsText += text;	// several neighbours in the same frame get one notice
	}
}

void GuardDialog::PostNeighborSaved(const std::string& path, int32_t x, int32_t z)
{
	std::lock_guard<std::mutex> lock(inboxMutex);

	if (path != savedNeighborsPath)
	{
		savedNeighborTiles.clear();
	}
	savedNeighborsPath = path;
	if (std::find(savedNeighborTiles.begin(), savedNeighborTiles.end(), std::make_pair(x, z)) == savedNeighborTiles.end())
	{
		savedNeighborTiles.emplace_back(x, z);
	}
}

void GuardDialog::PostSynced(const std::string& hashcode)
{
	std::lock_guard<std::mutex> lock(inboxMutex);
	syncedHashcodes.push_back(hashcode);
}

void GuardDialog::PostNeighborConnectionsRemoved(const std::string& path, int32_t x, int32_t z, const std::vector<Bridge::Connection>& connections)
{
	std::lock_guard<std::mutex> lock(inboxMutex);

	if (path != removedConnectionsPath)
	{
		removedConnections.clear();
	}
	removedConnectionsPath = path;
	removedConnections.insert(removedConnections.end(), connections.begin(), connections.end());
}

void GuardDialog::PostNeighborMeltdown(const std::string& mayor, const std::string& city)
{
	std::lock_guard<std::mutex> lock(inboxMutex);

	neighborMeltdowns.emplace_back(mayor, city);
}

void GuardDialog::PostNeighborDisaster(const std::string& mayor, const std::string& city, const std::string& disaster, const std::string& text)
{
	std::lock_guard<std::mutex> lock(inboxMutex);

	neighborDisasters.push_back({ mayor, city, disaster, text });
}

void GuardDialog::PostNeighborDeals(const std::string& path, int32_t x, int32_t z, const std::string& title, const std::string& text, const Bridge::NeighborDeals& deals)
{
	std::lock_guard<std::mutex> lock(inboxMutex);

	PendingDeals pending;
	pending.path = path;
	pending.x = x;
	pending.z = z;
	pending.title = title;
	pending.text = text;
	pending.deals = deals;
	neighborDeals.push_back(pending);
}

void GuardDialog::PostClaimPrompt(const std::string& path, const std::string& title, const std::string& text, int32_t minutes)
{
	std::lock_guard<std::mutex> lock(inboxMutex);

	Warning prompt;
	prompt.claimPrompt = true;
	prompt.path = path;
	prompt.title = title;
	prompt.text = text;
	prompt.minutes = minutes;
	pendingWarning = prompt;
}

void GuardDialog::SetAutosavingHandler(AutosavingFunction handler)
{
	autosavingHandler = std::move(handler);
}

void GuardDialog::PostAutosave(const std::string& path, int32_t minutes, bool now)
{
	std::lock_guard<std::mutex> lock(inboxMutex);

	postedAutosavePath = path;
	postedAutosaveMinutes = minutes;
	postedAutosaveNow = now;
}

// Whether a disaster is going on in `pCity`, when the game doesn't let the player save
static bool IsDisasterOngoing(cISC4City* pCity)
{
	cISC4DisasterLayer* pDisasterLayer = pCity->GetDisasterLayer();
	return pDisasterLayer && pDisasterLayer->IsADisasterOngoing();
}

// Saves the open city when it's due (see `PostAutosave`): after enough time with it open, paused or not (players build while it's paused), and only while nothing modal (eg. a
// dialog of the game's) is open and there's no disaster, since the game can't save then
void GuardDialog::Autosave()
{
	ULONGLONG now = GetTickCount64();
	ULONGLONG elapsed = autosaveLastTick ? now - autosaveLastTick : 0;
	autosaveLastTick = now;

	if (autosavePath.empty() || !IsOpenCity(autosavePath))
	{
		return;
	}

	cISC4AppPtr pApp;
	cISC4City* pCity = pApp ? pApp->GetCity() : nullptr;
	if (!pCity || !pCity->GetEstablished())
	{
		return;
	}

	autosavePlayed += elapsed;

	// The notice first, then the save once it's been drawn, since the game doesn't draw while it saves
	if (autosaveSaveAt)
	{
		// A disaster that started meanwhile puts it off until it's over
		if (IsDisasterOngoing(pCity))
		{
			Log::Line("Putting off the autosave until the disaster is over");
			autosaveSaveAt = 0;
			autosaveNow = true;
			HideAutosaveNotice();
		}
		else if (now >= autosaveSaveAt && !IsGameModal())
		{
			autosaveSaveAt = 0;
			autosaveSaving = true;
			autosaveRequestedAt = now;
			pApp->RequestSaveCity(false, false);	// false: not the game's own "saved" notice; false: also the region view's picture of the city, like Ctrl+S
		}
		return;
	}

	// If the game didn't start saving, it isn't going to, so the notice goes
	if (autosaveSaving && autosaveRequestedAt && now - autosaveRequestedAt >= kAutosaveStartWait)
	{
		Log::Line("The game didn't save the city for the autosave");
		autosaveSaving = false;
		autosaveRequestedAt = 0;
		HideAutosaveNotice();
	}

	bool due = autosaveNow || (autosaveInterval > 0 && autosavePlayed >= autosaveInterval);
	if (!due || IsGameModal() || IsDisasterOngoing(pCity))
	{
		return;
	}

	Log::Line(autosaveNow ? "Saving the city to claim it" : "Autosaving the city");
	autosaveNow = false;
	autosavePlayed = 0;
	if (autosavingHandler)
	{
		autosavingHandler();
	}
	ShowAutosaveNotice();
	autosaveSaveAt = now + kAutosaveNoticeLead;
}

void GuardDialog::CitySaving()
{
	autosaveRequestedAt = 0;
}

void GuardDialog::CitySaved()
{
	autosavePlayed = 0;	// any save, so the next autosave is the interval after the last time the city was saved

	if (autosaveSaving)
	{
		autosaveSaving = false;
		autosaveNoticeHideAt = (std::max)(GetTickCount64(), autosaveNoticeShown + kAutosaveNoticeMinimum);
	}
}

// Shows the autosave notice at the top of the city view (see ui/AutosaveDialog.ui)
void GuardDialog::ShowAutosaveNotice()
{
	HideAutosaveNotice();

	cIGZWin* pNewParent = getParent ? getParent() : nullptr;
	if (!pNewParent)
	{
		return;
	}

	cGZPersistResourceKey key(0x00000000, kDialogGroup, kAutosaveInstance);
	cIGZWin* pNewWin = nullptr;
	if (!SC4UI::CreateWindowFromScript(key, pNewParent, kAutosaveID, GZIID_cIGZWin, reinterpret_cast<void**>(&pNewWin)) || !pNewWin)
	{
		if (pNewWin)
		{
			pNewWin->Release();
		}
		Log::Line("Unable to create the autosave notice. Is sc4mp-dll-ui.dat in the Plugins folder?");
		return;
	}

	pAutosaveParent = pNewParent;
	pAutosaveParent->AddRef();
	pAutosaveWin = pNewWin;
	pAutosaveParent->ChildAdd(pAutosaveWin);

	// Centered at the top of the view. The pinned gzcom-dll's GZWinMoveTo moves by an offset (see GZWinInterfaces.h).
	int32_t dx = (pAutosaveParent->GetW() - pAutosaveWin->GetW()) / 2 - pAutosaveWin->GetL();
	int32_t dy = 48 - pAutosaveWin->GetT();
	pAutosaveWin->GZWinMoveTo(dx, dy);
	pAutosaveWin->PullToFront();
	pAutosaveWin->ShowWindow();

	autosaveNoticeShown = GetTickCount64();
	autosaveNoticeHideAt = autosaveNoticeShown + kAutosaveNoticeMaximum;
	Log::Line("Showing the autosave notice at " + std::to_string(pAutosaveWin->GetL()) + ", " + std::to_string(pAutosaveWin->GetT()) + " (" + std::to_string(pAutosaveWin->GetW()) + " by " + std::to_string(pAutosaveWin->GetH()) + ") in a view " + std::to_string(pAutosaveParent->GetW()) + " by " + std::to_string(pAutosaveParent->GetH()) + (pAutosaveWin->IsVisible() ? ", visible" : ", hidden"));
}

void GuardDialog::HideAutosaveNotice()
{
	if (pAutosaveWin)
	{
		if (pAutosaveParent)
		{
			pAutosaveParent->ChildDelete(pAutosaveWin);
			pAutosaveParent->InvalidateSelf();
		}
		pAutosaveWin->Release();
		pAutosaveWin = nullptr;
	}
	if (pAutosaveParent)
	{
		pAutosaveParent->Release();
		pAutosaveParent = nullptr;
	}
	autosaveNoticeHideAt = 0;
}

void GuardDialog::CityOpened(const std::string& path)
{
	// The commands the advice scripts run, including the trigger that reports a nuclear meltdown, which the game can run at any time
	auto registerCommands = [&]() { RegisterAdviceCommands(); };
	GuardedCall("adding SC4MP's commands to the advisors", registerCommands);

	autosavePath.clear();	// until the launcher says the city is the player's
	autosaveSaveAt = 0;
	autosaveSaving = false;
	autosaveRequestedAt = 0;
	HideAutosaveNotice();
	warnedPath.clear();
	renamedPath.clear();
	openedTime = GetTickCount64();

	std::optional<Warning> claim;
	{
		std::lock_guard<std::mutex> lock(inboxMutex);
		for (const Warning& candidate : claims)
		{
			if (IsSameSavegame(candidate.path, path))
			{
				claim = candidate;
				break;
			}
		}
	}

	if (claim)
	{
		claim->path = path;	// the game's spelling, which IsOpenCity compares with
		Log::Line("The opened city is in the launcher's list of other mayors' cities, so it's warned about right away");
		Show(*claim);
	}

	// A deal saved twice before (eg. by an older SC4MP DLL) shows up as two line items in the budget
	auto dedupe = [&]() { CancelDuplicateDeals(); };
	GuardedCall("checking the city's neighbour deals", dedupe);
}

void GuardDialog::Detach()
{
	// An alert the player hasn't closed (eg. when leaving the city) comes back in the next view
	if (shownAlert && !closeRequested)
	{
		std::lock_guard<std::mutex> lock(inboxMutex);
		alerts.push_front(*shownAlert);
	}
	shownAlert.reset();
	shownClaimPrompt.reset();
	closeRequested = false;
	waitingForGame = false;
	StopDragging();

	if (pWin)
	{
		cRZAutoRefCount<cIGZWinGen> pWinGen;
		if (pWin->QueryInterface(kGZIID_cIGZWinGen, pWinGen.AsPPVoid()))
		{
			pWinGen->SetWinProc(nullptr);
		}

		if (pParent)
		{
			pParent->ChildDelete(pWin);
			pParent->InvalidateSelf();
		}

		pWin->Release();
		pWin = nullptr;
	}

	if (pParent)
	{
		pParent->Release();
		pParent = nullptr;
	}
}

bool GuardDialog::QueryInterface(uint32_t riid, void** ppvObj)
{
	if (riid == GZIID_cIGZWinProc)
	{
		*ppvObj = static_cast<cIGZWinProc*>(this);
		AddRef();
		return true;
	}

	return cRZBaseSystemService::QueryInterface(riid, ppvObj);
}

uint32_t GuardDialog::AddRef()
{
	return cRZBaseSystemService::AddRef();
}

uint32_t GuardDialog::Release()
{
	return cRZBaseSystemService::Release();
}

bool GuardDialog::Init()
{
	return true;
}

bool GuardDialog::Shutdown()
{
	return true;
}

bool GuardDialog::OnTick(uint32_t unknown1)
{
	// Removed here rather than in the click, since the click is still being handled by the window's own button
	if (closeRequested)
	{
		Detach();
	}

	// Likewise, so the city isn't torn down while the game is still handling the click
	if (exitRequested)
	{
		exitRequested = false;

		cISC4AppPtr pApp;
		if (pApp && pApp->GetCity())
		{
			Log::Line("Going back to the region without saving");

			// False: no "save before exiting?" prompt. This doesn't save, like sc4-auto-update-city-thumbnails,
			// which saves first with RequestSaveCity when it wants to.
			pApp->RequestGoToRegionView(false);
		}
	}

	std::optional<Warning> warning;
	std::string newTakeoverPath;
	std::string newTakeoverMayor;
	std::string newNeighborConnectionsPath;
	std::vector<std::pair<int32_t, int32_t>> newNeighborConnectionTiles;
	std::string newNeighborConnectionsTitle;
	std::string newNeighborConnectionsText;
	std::vector<Bridge::NeighborAdvice> newNeighborAdvices;
	std::vector<PendingDeals> newNeighborDeals;
	std::string newSavedNeighborsPath;
	std::vector<std::pair<int32_t, int32_t>> newSavedNeighborTiles;
	std::string newRemovedConnectionsPath;
	std::vector<Bridge::Connection> newRemovedConnections;
	std::vector<std::string> newSyncedHashcodes;
	std::optional<std::string> newAutosavePath;
	int32_t newAutosaveMinutes = 0;
	bool newAutosaveNow = false;
	std::vector<std::pair<std::string, std::string>> newNeighborMeltdowns;
	std::vector<std::vector<std::string>> newNeighborDisasters;
	{
		std::lock_guard<std::mutex> lock(inboxMutex);
		warning.swap(pendingWarning);
		newTakeoverPath.swap(takeoverPath);
		newTakeoverMayor.swap(takeoverMayor);
		newNeighborConnectionsPath.swap(neighborConnectionsPath);
		newNeighborConnectionTiles.swap(neighborConnectionTiles);
		newNeighborConnectionsTitle.swap(neighborConnectionsTitle);
		newNeighborConnectionsText.swap(neighborConnectionsText);
		newNeighborAdvices.swap(neighborAdvices);
		newNeighborDeals.swap(neighborDeals);
		newSavedNeighborsPath.swap(savedNeighborsPath);
		newSavedNeighborTiles.swap(savedNeighborTiles);
		newRemovedConnectionsPath.swap(removedConnectionsPath);
		newRemovedConnections.swap(removedConnections);
		newSyncedHashcodes.swap(syncedHashcodes);
		newAutosavePath.swap(postedAutosavePath);
		newAutosaveMinutes = postedAutosaveMinutes;
		newAutosaveNow = postedAutosaveNow;
		newNeighborMeltdowns.swap(neighborMeltdowns);
		newNeighborDisasters.swap(neighborDisasters);
	}

	// Each in a guard, so a fault in the game's code for one of them skips it instead of crashing the game
	if (!newTakeoverPath.empty())
	{
		auto takeOver = [&]() { TakeOver(newTakeoverPath, newTakeoverMayor); };
		GuardedCall("taking over the city", takeOver);
	}

	if (!newNeighborConnectionTiles.empty())
	{
		auto build = [&]() { BuildNeighborConnections(newNeighborConnectionsPath, newNeighborConnectionTiles, newNeighborConnectionsTitle, newNeighborConnectionsText, newNeighborAdvices); };
		GuardedCall("building the neighbours' connections", build);
	}

	// Neighbours whose savegames were replaced, so the open city sees what changed there, eg. a new power plant they could sell
	// power from. New connections and deals reload them too, below.
	if (!newSavedNeighborTiles.empty() && IsOpenCity(newSavedNeighborsPath))
	{
		auto reload = [&]() { ReloadSavedNeighbors(newSavedNeighborTiles); };
		GuardedCall("reloading the cities saved by other mayors", reload);
	}

	// The open city's end of connections its neighbours removed (after the neighbours are reloaded, above)
	if (!newRemovedConnections.empty() && IsOpenCity(newRemovedConnectionsPath))
	{
		auto remove = [&]() { RemoveNeighborConnections(newRemovedConnections); };
		GuardedCall("removing the connections the neighbours removed", remove);
	}

	// After the connections, since a deal needs one
	for (const PendingDeals& pending : newNeighborDeals)
	{
		auto apply = [&]() { ApplyNeighborDeals(pending); };
		GuardedCall("adding or cancelling the neighbours' deals", apply);
	}

	for (const std::pair<std::string, std::string>& meltdown : newNeighborMeltdowns)
	{
		auto warn = [&]() { WarnOfMeltdown(meltdown.first, meltdown.second); };
		GuardedCall("warning of the nuclear meltdown", warn);
	}

	for (const std::vector<std::string>& disaster : newNeighborDisasters)
	{
		auto warn = [&]() { WarnOfDisaster(disaster[0], disaster[1], disaster[2], disaster[3]); };
		GuardedCall("warning of the disaster", warn);
	}

	auto checkDisasters = [&]() { CheckDisasters(); };
	GuardedCall("checking for disasters", checkDisasters);

	// After all of the above, which the launcher posted before these
	for (const std::string& hashcode : newSyncedHashcodes)
	{
		if (syncedHandler)
		{
			syncedHandler(hashcode);
		}
	}

	if (newAutosavePath)
	{
		// The launcher says so again after each push, which doesn't start the count over, since the save it pushed already did (see CitySaved)
		if (*newAutosavePath != autosavePath)
		{
			autosavePlayed = 0;
		}
		autosavePath = *newAutosavePath;
		autosaveInterval = static_cast<ULONGLONG>((std::max)(newAutosaveMinutes, 0)) * 60 * 1000;
		autosaveNow = autosaveNow || newAutosaveNow;
	}
	Autosave();
	if (pAutosaveWin && autosaveNoticeHideAt && GetTickCount64() >= autosaveNoticeHideAt)
	{
		HideAutosaveNotice();
	}

	// The game's own prompt just after the city opens comes first, since it's modal and in front: the warning waits for
	// it, hidden, and comes after it
	if (pWin && !waitingForGame && openedTime && GetTickCount64() - openedTime < kPromptWait && IsGameModal())
	{
		waitingForGame = true;
		pWin->HideWindow();
	}
	// Hidden with the game's UI (eg. for a screenshot), like the chat panel
	if (pWin && GetTickCount64() - lastUICheck >= kUICheckInterval)
	{
		lastUICheck = GetTickCount64();
		bool hidden = ChatPanel::IsGameUIHidden();
		if (hidden != uiHidden)
		{
			uiHidden = hidden;
			if (hidden)
			{
				StopDragging();
				pWin->HideWindow();
			}
			else if (!waitingForGame)
			{
				pWin->PullToFront();
				pWin->ShowWindow();
			}
		}
	}

	if (pWin && waitingForGame && !IsGameModal() && !uiHidden)
	{
		waitingForGame = false;
		pWin->PullToFront();
		pWin->ShowWindow();
		Log::Line("Showing the claimed city warning after the game's prompt");
	}

	// The launcher's alerts, one at a time, once nothing else is shown
	if (!pWin)
	{
		std::optional<Warning> alert;
		{
			std::lock_guard<std::mutex> lock(inboxMutex);
			if (!alerts.empty())
			{
				alert = alerts.front();
				alerts.pop_front();
			}
		}
		if (alert)
		{
			Show(*alert);
		}
	}

	if (warning)
	{
		// The player may have left the city (or opened another) before the launcher answered
		if (IsSameSavegame(warning->path, warnedPath))
		{
			Log::Line("Ignored the launcher's claimed city warning, since the city was already warned about when it opened");
		}
		else if (IsOpenCity(warning->path))
		{
			Show(*warning);
		}
		else
		{
			Log::Line("Ignored a claimed city warning for a city that isn't open anymore: " + warning->city);
		}
	}

	return true;
}

void GuardDialog::Show(const Warning& warning)
{
	Detach();	// a warning shown over an alert puts the alert back, to come after it
	if (warning.alert)
	{
		shownAlert = warning;
	}
	else
	{
		warnedPath = warning.path;
	}

	cIGZWin* pNewParent = nullptr;
	if (getParent)
	{
		pNewParent = getParent();
	}
	if (!pNewParent)
	{
		return;
	}

	uint32_t instance = kDialogInstance;
	if (warning.alert)
	{
		instance = kAlertInstance;
	}
	else if (warning.claimPrompt)
	{
		instance = kClaimInstance;
		shownClaimPrompt = warning;
	}
	cGZPersistResourceKey key(0x00000000, kDialogGroup, instance);
	cIGZWin* pNewWin = nullptr;

	if (!SC4UI::CreateWindowFromScript(key, pNewParent, kDialogID, GZIID_cIGZWin, reinterpret_cast<void**>(&pNewWin)) || !pNewWin)
	{
		if (pNewWin)
		{
			pNewWin->Release();
		}

		Log::Line("Unable to create the claimed city warning. Is sc4mp-dll-ui.dat in the Plugins folder?");
		return;
	}

	pParent = pNewParent;
	pParent->AddRef();

	pWin = pNewWin;
	pParent->ChildAdd(pWin);

	// Button clicks and the mouse on the warning go to its window proc, which is this
	cRZAutoRefCount<cIGZWinGen> pWinGen;
	if (pWin->QueryInterface(kGZIID_cIGZWinGen, pWinGen.AsPPVoid()))
	{
		pWinGen->SetWinProc(this);
	}

	if (warning.alert || warning.claimPrompt)
	{
		SetText(kTitleID, warning.title);
		ShowOwner(warning.text, kAlertSpare);
	}
	else
	{
		ShowOwner(warning.city + " belongs to " + warning.owner + ".");
	}

	// Centered in the view. The pinned gzcom-dll's GZWinMoveTo moves by an offset (see GZWinInterfaces.h).
	int32_t dx = (pParent->GetW() - pWin->GetW()) / 2 - pWin->GetL();
	int32_t dy = (pParent->GetH() - pWin->GetH()) / 2 - pWin->GetT();
	pWin->GZWinMoveTo(dx, dy);

	// It waits, hidden, while one of the game's dialogs is up (see OnTick), or while the game's UI is hidden
	uiHidden = ChatPanel::IsGameUIHidden();
	lastUICheck = GetTickCount64();
	if (uiHidden)
	{
		pWin->HideWindow();
	}
	else if (IsGameModal())
	{
		waitingForGame = true;
		pWin->HideWindow();
	}
	else
	{
		pWin->PullToFront();
		pWin->ShowWindow();
	}

	if (warning.alert)
	{
		Log::Line("Showing the launcher's alert: " + warning.title);
	}
	else if (warning.claimPrompt)
	{
		Log::Line("Asking the player whether to claim the city: " + warning.text);
	}
	else
	{
		Log::Line("Showing the claimed city warning: " + warning.city + " belongs to " + warning.owner);
	}
}

// The game's button clicks, and the mouse on the warning, which doesn't reach the map under it, like the chat panel's
bool GuardDialog::DoWinProcMessage(cIGZWin* pSender, cGZMessage& msg)
{
	int32_t x = static_cast<int32_t>(msg.dwData1);
	int32_t y = static_cast<int32_t>(msg.dwData2);

	switch (msg.dwMessageType)
	{
	case kGZWinMessageCommand:
		if (msg.dwData1 != kGZWinCommandButtonClicked)
		{
			return false;
		}
		return Click(msg.dwData2);	// the button's ID
	case kGZWinMessageMouseDownL:
		StartDragging(x, y);
		return true;
	case kGZWinMessageMouseUpL:
		StopDragging();
		return true;
	case kGZWinMessageMouseDownR:
	case kGZWinMessageMouseUpR:
	case kGZWinMessageMouseWheel:
		return true;
	case kGZWinMessageMouseMove:
		if (!dragging)
		{
			return false;	// left to the game, which shows the buttons' hover art
		}
		Drag(x, y);
		return true;
	}

	return false;
}

bool GuardDialog::DoWinMsg(cIGZWin* pSender, uint32_t dwMessageID, uint32_t data1, uint32_t data2, uint32_t data3)
{
	return false;
}

bool GuardDialog::Click(uint32_t buttonID)
{
	// The prompt to claim the city has the warning's buttons, as "Claim it" and "Not now"
	if (shownClaimPrompt)
	{
		switch (buttonID)
		{
		case kBackButtonID:
			Log::Line("The player chose to claim the city, so it's saved now");
			autosavePath = shownClaimPrompt->path;
			autosaveInterval = static_cast<ULONGLONG>((std::max)(shownClaimPrompt->minutes, 0)) * 60 * 1000;
			autosavePlayed = 0;
			autosaveNow = true;
			Close();
			return true;
		case kStayButtonID:
			Log::Line("The player chose not to claim the city now");
			Close();
			return true;
		}
		return false;
	}

	switch (buttonID)
	{
	case kBackButtonID:
		Log::Line("The player chose to go back to the region");
		Close();
		exitRequested = true;
		return true;
	case kStayButtonID:
		Log::Line("The player chose to look around");
		Close();
		return true;
	}

	return false;
}

// Hides the warning right away, and removes it on the next frame
void GuardDialog::Close()
{
	StopDragging();
	if (pWin)
	{
		pWin->HideWindow();
	}

	closeRequested = true;
}

// The warning is dragged by its title band, at a point from its top left corner. Its buttons take their presses themselves.
void GuardDialog::StartDragging(int32_t x, int32_t y)
{
	if (y >= kTitleBandHeight)
	{
		return;
	}

	dragging = true;
	dragX = x;
	dragY = y;

	// So the moves keep coming when a fast drag leaves the warning, and the release ends it
	cIGZWinMgrPtr pWinMgr;
	if (pWinMgr)
	{
		pWinMgr->GZSetCapture(pWin);
	}
}

// Moves the warning to follow the mouse, keeping it inside the view
void GuardDialog::Drag(int32_t x, int32_t y)
{
	cIGZWin* pView = nullptr;
	if (pWin)
	{
		pView = pWin->GetParentWin();
	}
	if (!pView || GetKeyState(VK_LBUTTON) >= 0)
	{
		StopDragging();	// the release was missed, eg. the game lost the focus
		return;
	}

	// The point is from the warning's top left corner, which moves with it
	int32_t newLeft = pWin->GetL() + x - dragX;
	int32_t newTop = pWin->GetT() + y - dragY;
	if (newLeft > pView->GetW() - pWin->GetW())
	{
		newLeft = pView->GetW() - pWin->GetW();
	}
	if (newTop > pView->GetH() - pWin->GetH())
	{
		newTop = pView->GetH() - pWin->GetH();
	}
	if (newLeft < 0)
	{
		newLeft = 0;
	}
	if (newTop < 0)
	{
		newTop = 0;
	}

	// The pinned gzcom-dll's GZWinMoveTo moves a window by an offset (see GZWinInterfaces.h)
	pWin->GZWinMoveTo(newLeft - pWin->GetL(), newTop - pWin->GetT());
	pView->InvalidateSelf();
}

void GuardDialog::StopDragging()
{
	cIGZWinMgrPtr pWinMgr;
	if (dragging && pWin && pWinMgr && pWinMgr->GZGetCapture() == pWin)
	{
		pWinMgr->GZReleaseCapture(pWin);
	}

	dragging = false;
}

// Shows the text (the warning's "<city> belongs to <owner>.", or an alert's) in full, on as many lines as it needs, and
// grows the dialog to fit, once the lines have used the `spare` space below the first one. Names are never shortened: the
// game allows long city names (up to 128 characters), and the line is the player's only way to tell which city it is.
void GuardDialog::ShowOwner(const std::string& text, int32_t spare)
{
	// Each of its own lines (an alert can have a few) is wrapped to fit
	std::vector<std::wstring> lines;
	std::wstring wide = Text::Utf8ToWide(text);
	size_t start = 0;
	while (start <= wide.size())
	{
		size_t end = wide.find(L'\n', start);
		if (end == std::wstring::npos)
		{
			end = wide.size();
		}
		std::wstring paragraph = wide.substr(start, end - start);

		// A blank line (between an alert's paragraphs) is kept
		if (paragraph.empty())
		{
			lines.push_back(L"");
		}

		for (const std::wstring& line : WrapToWidth(paragraph, kLineWidth))
		{
			lines.push_back(line);
		}
		start = end + 1;
	}

	// As many lines as this dialog has
	size_t count = 0;
	for (uint32_t id : kOwnerLineIDs)
	{
		if (pWin->GetChildWindowFromID(id))
		{
			count++;
		}
	}
	if (count == 0)
	{
		return;
	}

	// Six lines take any city name the game allows, but just in case, the rest goes on the last line
	while (lines.size() > count)
	{
		lines[count - 1] += L" " + lines[count];
		lines.erase(lines.begin() + count);
	}

	for (size_t i = 0; i < count; i++)
	{
		cIGZWin* pLine = pWin->GetChildWindowFromID(kOwnerLineIDs[i]);
		if (!pLine)
		{
			continue;
		}

		if (i < lines.size())
		{
			SetText(kOwnerLineIDs[i], Text::WideToUtf8(lines[i]));
			pLine->ShowWindow();
		}
		else
		{
			pLine->HideWindow();
		}
	}

	if (lines.size() <= 1)
	{
		return;
	}

	// The pinned gzcom-dll's GZWinMoveTo moves a window by an offset (see GZWinInterfaces.h). The frame is an edge
	// image, so its inset grows with the dialog.
	int32_t grow = static_cast<int32_t>(lines.size() - 1) * kLineHeight - spare;
	if (grow <= 0)
	{
		return;
	}
	for (uint32_t id : kBelowOwnerIDs)
	{
		cIGZWin* pBelow = pWin->GetChildWindowFromID(id);
		if (pBelow)
		{
			pBelow->GZWinMoveTo(0, grow);
		}
	}

	// The sign stays in the middle of the message
	cIGZWin* pSign = pWin->GetChildWindowFromID(kSignID);
	if (pSign)
	{
		pSign->GZWinMoveTo(0, grow / 2);
	}

	pWin->SetH(pWin->GetH() + grow);
}

void GuardDialog::SetText(uint32_t id, const std::string& text)
{
	if (!pWin)
	{
		return;
	}

	cRZAutoRefCount<cIGZWinText> pText;
	if (pWin->GetChildAs(id, kGZIID_cIGZWinText, pText.AsPPVoid()))
	{
		pText->SetCaption(cRZBaseString(text));
	}
}

// Whether two paths are the same savegame. Only the region's folder and the file are compared, without case, since the
// launcher and the game may spell the rest differently (eg. through Wine, or with a different user folder).
bool GuardDialog::IsSameSavegame(const std::string& a, const std::string& b)
{
	auto tail = [](const std::string& path)
	{
		std::string lower = path;
		for (char& c : lower)
		{
			if (c == '/')
			{
				c = '\\';
			}
			c = static_cast<char>(tolower(static_cast<unsigned char>(c)));
		}

		size_t file = lower.find_last_of('\\');
		if (file == std::string::npos || file == 0)
		{
			return lower;
		}
		size_t folder = lower.find_last_of('\\', file - 1);
		if (folder == std::string::npos)
		{
			return lower;
		}
		return lower.substr(folder + 1);
	};

	if (a.empty() || b.empty())
	{
		return false;
	}
	return tail(a) == tail(b);
}

// Whether a dialog of the game's is up, which has the mouse and keys until it's answered
bool GuardDialog::IsGameModal()
{
	cIGZWinMgrPtr pWinMgr;
	return pWinMgr && pWinMgr->IsModal();
}

// The region view, the city's info and the server (its `mayor_name`) read the mayor name from the savegame, so the
// player's name shows there after their first save
void GuardDialog::TakeOver(const std::string& path, const std::string& mayor)
{
	if (mayor.empty())
	{
		return;
	}
	if (IsSameSavegame(path, renamedPath))
	{
		Log::Line("Ignored the launcher's takeover, since the mayor name was already set since the city opened");
		return;
	}
	if (!IsOpenCity(path))
	{
		Log::Line("Ignored a takeover for a city that isn't open anymore: " + path);
		return;
	}

	cISC4AppPtr pApp;
	cISC4City* pCity = pApp->GetCity();

	// Slot 17, as in upstream gzcom-dll, which declares it void, so its result isn't used. The game keeps text as UTF-8.
	pCity->SetMayorName(cRZBaseString(mayor.c_str()));
	renamedPath = path;

	Log::Line("Set the mayor name to " + mayor + " for this takeover");
}

// SC4 builds a city's end of its neighbours' connections when it loads the city. When the launcher replaced a neighbour's
// savegame while the city is open, the neighbour is reloaded from it, then the game is sent the message Reconcile Edges sends
// when it's done (city-changed, third value set), which builds the open city's end of every connection its neighbours have to
// it, the same way as on load. The terrain changes are Reconcile Edges' own and come before that message, so they aren't made.
void GuardDialog::BuildNeighborConnections(const std::string& path, const std::vector<std::pair<int32_t, int32_t>>& tiles, const std::string& title, const std::string& text, const std::vector<Bridge::NeighborAdvice>& advices)
{
	if (!IsOpenCity(path))
	{
		Log::Line("Ignored new neighbour connections for a city that isn't open anymore: " + path);
		return;
	}

	cISC4AppPtr pApp;
	cISC4City* pCity = pApp->GetCity();
	cISC4Region* pRegion = pApp->GetRegion();
	if (!pCity->GetEstablished() || !pRegion)
	{
		return;	// SC4 builds all of them when the city is established
	}

	// Connections the city was loaded with are already built, so only the advisors tell the player
	bool loaded = !advices.empty() && advices.front().loaded;
	if (!loaded)
	{
		for (const std::pair<int32_t, int32_t>& tile : tiles)
		{
			ReloadNeighbor(tile.first, tile.second);
		}

		cIGZMessageServer2Ptr pMsgServ;
		if (!pMsgServ)
		{
			return;
		}

		cRZMessage2Standard message;
		message.SetType(kSC4MessageRegionalCityChanged);
		message.SetData1(0);
		message.SetData2(1);
		message.SetData3(1);
		message.AddRef();	// it's on the stack, so it must never be released to zero
		pMsgServ->MessageSend(static_cast<cIGZMessage2Standard*>(&message));	// the game reads it as a cIGZMessage2Standard

		Log::Line("Built the open city's end of its neighbours' connections");
	}

	// The advisors tell the player, like the game's own advice, or a notice does if they can't
	bool advised = !advices.empty();
	for (const Bridge::NeighborAdvice& advice : advices)
	{
		if (!ShowNeighborAdvice(advice))
		{
			advised = false;
		}
	}
	if (!advised && !text.empty())
	{
		PostAlert(title, text);
	}
}

// Has the advisor for a neighbour's new connections (transportation for roads, highways, rail, subways and monorails, or utilities for power and water) tell the player, with a link
// that jumps to where one of them comes in and one to the neighbour deals. The advice script shows it when the DLL pushes its event,
// and fills in the names from the globals set here. Returns false if it couldn't be shown, eg. with an old launcher.
bool GuardDialog::ShowNeighborAdvice(const Bridge::NeighborAdvice& advice)
{
	uint32_t eventID = 0;
	if (advice.advisor == "transportation")
	{
		eventID = kNeighborConnectionTransportationEvent;
	}
	else if (advice.advisor == "road")
	{
		eventID = kNeighborConnectionRoadEvent;
	}
	else if (advice.advisor == "highway")
	{
		eventID = kNeighborConnectionHighwayEvent;
	}
	else if (advice.advisor == "rail")
	{
		eventID = kNeighborConnectionRailEvent;
	}
	else if (advice.advisor == "subway")
	{
		eventID = kNeighborConnectionSubwayEvent;
	}
	else if (advice.advisor == "monorail")
	{
		eventID = kNeighborConnectionMonorailEvent;
	}
	else if (advice.advisor == "power")
	{
		eventID = kNeighborConnectionPowerEvent;
	}
	else if (advice.advisor == "water")
	{
		eventID = kNeighborConnectionWaterEvent;
	}
	else
	{
		return false;
	}

	std::vector<std::pair<std::string, std::string>> globals;
	globals.emplace_back("sc4mp_neighbor_mayor", advice.mayor);
	globals.emplace_back("sc4mp_neighbor_city", advice.city);
	globals.emplace_back("sc4mp_neighbor_" + advice.advisor + "_networks", advice.networks);

	// The middle of the cell (the game's own subjects are in cells, not meters)
	return PushAdvice(advice.advisor, eventID, globals, true, advice.cellX + 0.5f, advice.cellZ + 0.5f);
}

// Pushes the advice script's event `eventID` (ui/NeighborAdvice.lua) after setting the Lua `globals` its text uses, with the location its
// go-to link jumps to, if it has one. A neighbour saving again and again shouldn't bring up an advisor every time, so each kind of advice
// (`key`) waits a while before it's shown again; it still counts as shown. Returns false if it couldn't be pushed.
bool GuardDialog::PushAdvice(const std::string& key, uint32_t eventID, const std::vector<std::pair<std::string, std::string>>& globals, bool hasLocation, float x, float z)
{
	ULONGLONG now = GetTickCount64();
	std::map<std::string, ULONGLONG>::iterator last = lastAdviceTimes.find(key);
	if (last != lastAdviceTimes.end() && now - last->second < kAdviceCooldown)
	{
		Log::Line("Skipped the " + key + " advice, which was shown less than " + std::to_string(kAdviceCooldown / 1000) + " seconds ago");
		return true;
	}

	cISC4AppPtr pApp;
	cISC4City* pCity = pApp->GetCity();
	cISC4AdvisorSystem* pAdvisorSystem = pCity->GetAdvisorSystem();
	if (!pAdvisorSystem)
	{
		return false;
	}
	cISCLua* pLua = pAdvisorSystem->GetScriptingContext();
	if (!pLua)
	{
		return false;
	}

	// SetGlobalValue doesn't set Lua globals the text can use, so they're set in its Lua directly
	for (const std::pair<std::string, std::string>& global : globals)
	{
		pLua->PushString(global.second.c_str());
		pLua->SetGlobal(global.first.c_str());
	}

	cRZAutoRefCount<cISC4AdviceSubject> pSubject;
	if (hasLocation && RZGetCOMDllDirector()->GZCOM()->GetClassObject(kSC4AdviceSubjectClassID, kSC4AdviceSubjectIID, pSubject.AsPPVoid()))
	{
		pSubject->SetLocation(x, z);
	}

	bool pushed = pAdvisorSystem->PushEvent(static_cast<int32_t>(eventID), pSubject);
	Log::Line("Pushed the " + key + " advice: " + std::to_string(pushed));
	if (pushed)
	{
		lastAdviceTimes[key] = now;
	}
	return pushed;
}

// Neighbours whose savegames were replaced, so the open city sees what changed there, eg. a new power plant they could sell power from
void GuardDialog::ReloadSavedNeighbors(const std::vector<std::pair<int32_t, int32_t>>& tiles)
{
	cISC4AppPtr pApp;
	cISC4City* pCity = pApp->GetCity();
	if (pCity && pCity->GetEstablished())
	{
		for (const std::pair<int32_t, int32_t>& tile : tiles)
		{
			ReloadNeighbor(tile.first, tile.second);
		}
		cISC4NeighborsSimulator* pSimulator = reinterpret_cast<cISC4NeighborsSimulator*>(pCity->GetNeighborsSimulator());
		if (pSimulator)
		{
			pSimulator->UpdateCommodityStats(pCity);	// what the city could buy or sell from its neighbours, as the game works out every month
		}
		Log::Line("Reloaded " + std::to_string(tiles.size()) + " cities saved by other mayors");
	}
}

// Removes the open city's end of connections its neighbours removed
void GuardDialog::RemoveNeighborConnections(const std::vector<Bridge::Connection>& connections)
{
	cISC4AppPtr pApp;
	cISC4City* pCity = pApp->GetCity();
	cISC4NeighborsSimulator* pSimulator = nullptr;
	if (pCity && pCity->GetEstablished())
	{
		pSimulator = reinterpret_cast<cISC4NeighborsSimulator*>(pCity->GetNeighborsSimulator());
	}
	if (pSimulator)
	{
		for (const Bridge::Connection& connection : connections)
		{
			if (pSimulator->HasConnection(connection.type, connection.x, connection.z))
			{
				pSimulator->DeleteConnection(connection.type, connection.x, connection.z);
				Log::Line("Removed the connection " + std::to_string(connection.type) + " at " + std::to_string(connection.x) + ", " + std::to_string(connection.z));
			}
			else
			{
				Log::Line("No connection " + std::to_string(connection.type) + " at " + std::to_string(connection.x) + ", " + std::to_string(connection.z) + " to remove");
			}
		}
	}
}

// Adds the deals a neighbour made with the open city, and cancels the ones it cancelled, as the game does when the city loads: it reloads
// the neighbour from its savegame, then copies its deals with this city from this city's side. Then the utilities advisor tells the
// player, or a notice does if it can't. Deals the city was loaded with are already there, so then only the advisor speaks.
void GuardDialog::ApplyNeighborDeals(const PendingDeals& pending)
{
	if (!IsOpenCity(pending.path))
	{
		Log::Line("Ignored neighbour deals for a city that isn't open anymore: " + pending.path);
		return;
	}

	cISC4AppPtr pApp;
	cISC4City* pCity = pApp->GetCity();
	if (!pCity->GetEstablished())
	{
		return;
	}

	const Bridge::NeighborDeals& deals = pending.deals;
	if (!deals.loaded)
	{
		cISC4NeighborsSimulator* pSimulator = reinterpret_cast<cISC4NeighborsSimulator*>(pCity->GetNeighborsSimulator());	// declared as intptr_t in the pinned gzcom-dll
		if (!pSimulator || !ReloadNeighbor(pending.x, pending.z))
		{
			return;
		}

		// The deals the open city has with that neighbour, by type
		std::vector<int32_t> existing;
		int32_t cancelled = 0;
		{
			SC4List<cISC4NeighborDeal*> cityDeals;
			pSimulator->FindDealsAll(cityDeals);
			cityDeals.ForEach([&](cISC4NeighborDeal*& pDeal)
			{
				int32_t otherX = 0;
				int32_t otherZ = 0;
				pDeal->GetRegionCellOnOtherSideOfConnection(otherX, otherZ);
				if (!IsInCity(otherX, otherZ, pending.x, pending.z, deals.neighborSize))
				{
					return;
				}
				if (std::find(deals.removed.begin(), deals.removed.end(), pDeal->GetType()) != deals.removed.end())
				{
					pDeal->Cancel();
					cancelled++;
				}
				else
				{
					existing.push_back(pDeal->GetType());
				}
			});
		}

		// The neighbour's deals with the open city, from the open city's side, that it doesn't have yet. The neighbour comes from the
		// simulator's list of adjacent cities, since the pinned gzcom-dll's Region::GetCity doesn't return a regional city.
		int32_t added = 0;
		SC4List<cISC4RegionalCity*> cities;
		pSimulator->GetAdjacentCities(cities, false);
		cities.ForEach([&](cISC4RegionalCity*& pNeighbor)
		{
			int32_t neighborX = 0;
			int32_t neighborZ = 0;
			if (!pNeighbor || !pNeighbor->GetPosition(neighborX, neighborZ))
			{
				return;
			}
			Log::Line("Adjacent city at " + std::to_string(neighborX) + ", " + std::to_string(neighborZ));
			if (neighborX != pending.x || neighborZ != pending.z)
			{
				return;
			}
			pNeighbor->UpdateLocalDeals();	// as the game does before reading them when the city loads

			// The pinned gzcom-dll declares GetLocalDeals with a std::list, but the game fills in its own list, which is passed by reference all the same
			SC4List<cISC4NeighborDeal*> neighborDeals;
			pNeighbor->GetLocalDeals(reinterpret_cast<std::list<cISC4NeighborDeal*>&>(neighborDeals));
			neighborDeals.ForEach([&](cISC4NeighborDeal*& pNeighborDeal)
			{
				cISC4NeighborDeal* pDeal = nullptr;
				if (!pNeighborDeal || !pNeighborDeal->Clone(&pDeal, false) || !pDeal)
				{
					return;
				}

				int32_t cityX = 0;
				int32_t cityZ = 0;
				int32_t otherX = 0;
				int32_t otherZ = 0;
				pDeal->GetRegionCellOnCitySideOfConnection(cityX, cityZ);
				pDeal->GetRegionCellOnOtherSideOfConnection(otherX, otherZ);
				int32_t type = pDeal->GetType();
				Log::Line("Neighbour's deal " + std::to_string(type) + " from " + std::to_string(cityX) + ", " + std::to_string(cityZ) + " to " + std::to_string(otherX) + ", " + std::to_string(otherZ));
				bool wanted = std::find(deals.added.begin(), deals.added.end(), type) != deals.added.end();
				bool known = std::find(existing.begin(), existing.end(), type) != existing.end();

				// The game's own lookup too, by type and city, whichever end of the connection its deal has, so a deal the open city
				// already has (eg. one its mayor made) is never added again
				SC4List<cISC4NeighborDeal*> sameDeals;
				pSimulator->FindDeals(type, pNeighbor, sameDeals);
				sameDeals.ForEach([&](cISC4NeighborDeal*& pSameDeal)
				{
					if (pSameDeal && !pSameDeal->CheckFlagsOr(kDealEndedFlags))
					{
						if (wanted && !known)
						{
							Log::Line("The open city already has the neighbour's deal " + std::to_string(type) + ", so it isn't added again");
						}
						known = true;
					}
				});

				if (IsInCity(cityX, cityZ, deals.cityX, deals.cityZ, deals.citySize) && IsInCity(otherX, otherZ, pending.x, pending.z, deals.neighborSize) && wanted && !known)
				{
					ShiftDealDates(pCity, pDeal);
					pSimulator->AddDeal(pDeal);
					existing.push_back(type);
					added++;
				}
				pDeal->Release();
			});
		});

		pSimulator->MarkDealsDirty();
		Log::Line("Added " + std::to_string(added) + " and cancelled " + std::to_string(cancelled) + " deals with the neighbour at " + std::to_string(pending.x) + ", " + std::to_string(pending.z));
	}

	CancelDuplicateDeals();

	// All the open city's deals, to tell from the log how any deal came to be there twice
	cISC4NeighborsSimulator* pDealsSimulator = reinterpret_cast<cISC4NeighborsSimulator*>(pCity->GetNeighborsSimulator());
	if (pDealsSimulator)
	{
		SC4List<cISC4NeighborDeal*> allDeals;
		pDealsSimulator->FindDealsAll(allDeals);
		allDeals.ForEach([&](cISC4NeighborDeal*& pDeal)
		{
			if (!pDeal)
			{
				return;
			}
			int32_t cityX = 0;
			int32_t cityZ = 0;
			int32_t otherX = 0;
			int32_t otherZ = 0;
			pDeal->GetRegionCellOnCitySideOfConnection(cityX, cityZ);
			pDeal->GetRegionCellOnOtherSideOfConnection(otherX, otherZ);
			Log::Line("The open city's deal " + std::to_string(pDeal->GetType()) + " from " + std::to_string(cityX) + ", " + std::to_string(cityZ) + " to " + std::to_string(otherX) + ", " + std::to_string(otherZ) + ", flags " + std::to_string(pDeal->GetFlags()));
		});
	}

	bool advised = true;
	if (!deals.added.empty())
	{
		// The deals the advice's Decline link cancels
		declinableDealsX = pending.x;
		declinableDealsSize = deals.neighborSize;
		declinableDealsZ = pending.z;
		declinableDeals = deals.added;
		RegisterAdviceCommands();

		std::vector<std::pair<std::string, std::string>> globals;
		globals.emplace_back("sc4mp_neighbor_mayor", deals.mayor);
		globals.emplace_back("sc4mp_neighbor_city", deals.city);
		globals.emplace_back("sc4mp_neighbor_deals_added", deals.addedText);
		advised = PushAdvice("deals added", kNeighborDealAddedEvent, globals, false, 0, 0) && advised;
	}
	if (!deals.removed.empty())
	{
		std::vector<std::pair<std::string, std::string>> globals;
		globals.emplace_back("sc4mp_neighbor_mayor", deals.mayor);
		globals.emplace_back("sc4mp_neighbor_city", deals.city);
		globals.emplace_back("sc4mp_neighbor_deals_removed", deals.removedText);
		advised = PushAdvice("deals removed", kNeighborDealRemovedEvent, globals, false, 0, 0) && advised;
	}
	if (!advised && !pending.text.empty())
	{
		PostAlert(pending.title, pending.text);
	}
}

// Cancels all but the first of the open city's deals of one type with one neighbour, which the game would show as two line items (eg. two
// for buying power from the same city). The launcher reads a city's deals as one of each type, so the neighbour keeps its deal.
void GuardDialog::CancelDuplicateDeals()
{
	cISC4AppPtr pApp;
	cISC4City* pCity = pApp->GetCity();
	if (!pCity || !pCity->GetEstablished())
	{
		return;
	}
	cISC4NeighborsSimulator* pSimulator = reinterpret_cast<cISC4NeighborsSimulator*>(pCity->GetNeighborsSimulator());
	if (!pSimulator)
	{
		return;
	}

	// The types of the deals the city has
	std::vector<int32_t> types;
	{
		SC4List<cISC4NeighborDeal*> cityDeals;
		pSimulator->FindDealsAll(cityDeals);
		cityDeals.ForEach([&](cISC4NeighborDeal*& pDeal)
		{
			if (pDeal && std::find(types.begin(), types.end(), pDeal->GetType()) == types.end())
			{
				types.push_back(pDeal->GetType());
			}
		});
	}

	// Each neighbour's deals of each type, by the game's own lookup, whichever end of the connection the deal has
	int32_t cancelled = 0;
	SC4List<cISC4RegionalCity*> cities;
	pSimulator->GetAdjacentCities(cities, false);
	cities.ForEach([&](cISC4RegionalCity*& pNeighbor)
	{
		if (!pNeighbor)
		{
			return;
		}
		for (int32_t type : types)
		{
			bool kept = false;
			SC4List<cISC4NeighborDeal*> sameDeals;
			pSimulator->FindDeals(type, pNeighbor, sameDeals);
			sameDeals.ForEach([&](cISC4NeighborDeal*& pDeal)
			{
				if (!pDeal || pDeal->CheckFlagsOr(kDealEndedFlags))
				{
					return;
				}
				if (!kept)
				{
					kept = true;
					return;
				}
				int32_t neighborX = 0;
				int32_t neighborZ = 0;
				pNeighbor->GetPosition(neighborX, neighborZ);
				Log::Line("Cancelled the open city's second deal " + std::to_string(type) + " with the neighbour at " + std::to_string(neighborX) + ", " + std::to_string(neighborZ));
				pDeal->Cancel();
				cancelled++;
			});
		}
	});

	if (cancelled > 0)
	{
		pSimulator->MarkDealsDirty();
	}
}

// Adds the advice script's command for declining deals to the open city's advisor system, once per city
void GuardDialog::RegisterAdviceCommands()
{
	cISC4AppPtr pApp;
	cISC4AdvisorSystem* pAdvisorSystem = pApp->GetCity()->GetAdvisorSystem();
	if (!pAdvisorSystem || pAdvisorSystem == registeredAdvisorSystem)
	{
		return;
	}

	SCLuaUtil::RegisterLuaFunctionStatus status = SCLuaUtil::RegisterLuaFunction(pAdvisorSystem, "game", "sc4mp_decline_deals", DeclineNeighborDealsCommand);
	Log::Line("Registered game.sc4mp_decline_deals: " + std::to_string(static_cast<int32_t>(status)));
	SCLuaUtil::RegisterLuaFunctionStatus nuclearStatus = SCLuaUtil::RegisterLuaFunction(pAdvisorSystem, "game", "sc4mp_nuclear_free_zone", NuclearFreeZoneCommand);
	Log::Line("Registered game.sc4mp_nuclear_free_zone: " + std::to_string(static_cast<int32_t>(nuclearStatus)));
	SCLuaUtil::RegisterLuaFunctionStatus meltdownStatus = SCLuaUtil::RegisterLuaFunction(pAdvisorSystem, "game", "sc4mp_report_meltdown", ReportMeltdownCommand);
	Log::Line("Registered game.sc4mp_report_meltdown: " + std::to_string(static_cast<int32_t>(meltdownStatus)));
	if (status == SCLuaUtil::RegisterLuaFunctionStatus::Ok)
	{
		registeredAdvisorSystem = pAdvisorSystem;
	}
}

// The environment advisor comes up, angry, when a nuclear power plant exploded in another mayor's city, asking the player to declare
// a Nuclear Free Zone. Only in an established city; in the region view or god mode it's only a line in chat.
void GuardDialog::WarnOfMeltdown(const std::string& mayor, const std::string& city)
{
	cISC4AppPtr pApp;
	cISC4City* pCity = pApp->GetCity();
	if (!pCity || !pCity->GetEstablished())
	{
		Log::Line("No city open for the nuclear meltdown advice about " + city);
		return;
	}

	RegisterAdviceCommands();

	std::vector<std::pair<std::string, std::string>> globals;
	globals.emplace_back("sc4mp_meltdown_mayor", mayor);
	globals.emplace_back("sc4mp_meltdown_city", city);
	PushAdvice("meltdown", kNeighborMeltdownEvent, globals, false, 0, 0);
}

// The safety advisor comes up when a disaster started in another mayor's city in the region. Only in an established city. Each kind of
// disaster waits a while before it can come up again (see `PushAdvice`).
void GuardDialog::WarnOfDisaster(const std::string& mayor, const std::string& city, const std::string& disaster, const std::string& text)
{
	cISC4AppPtr pApp;
	cISC4City* pCity = pApp->GetCity();
	if (!pCity || !pCity->GetEstablished())
	{
		Log::Line("No city open for the disaster advice about " + city);
		return;
	}

	RegisterAdviceCommands();

	std::vector<std::pair<std::string, std::string>> globals;
	globals.emplace_back("sc4mp_disaster_mayor", mayor);
	globals.emplace_back("sc4mp_disaster_city", city);
	globals.emplace_back("sc4mp_disaster_text", text);
	PushAdvice("disaster " + disaster, kNeighborDisasterEvent, globals, false, 0, 0);
}

void GuardDialog::SetDisasterHandler(DisasterFunction handler)
{
	disasterHandler = std::move(handler);
}

// Reports each disaster that started in the open city since the last frame: one of a kind more than before. The counts of the city
// that was just opened are only noted, so a disaster already under way isn't reported again.
void GuardDialog::CheckDisasters()
{
	cISC4AppPtr pApp;
	cISC4City* pCity = pApp->GetCity();
	cISC4DisasterLayer* pLayer = nullptr;
	if (pCity && pCity->GetEstablished())
	{
		pLayer = pCity->GetDisasterLayer();
	}
	if (!pLayer)
	{
		disasterCity = nullptr;
		return;
	}

	bool opened = pCity != disasterCity;
	disasterCity = pCity;

	// Experiment only: log what the disaster layer says while a disaster is going on, to find how to tell which one it is
	static ULONGLONG lastExperimentLog = 0;
	if (pLayer->IsADisasterOngoing() && GetTickCount64() - lastExperimentLog > 3000)
	{
		lastExperimentLog = GetTickCount64();
		std::string line = "Experiment: disaster ongoing, locations " + std::to_string(pLayer->GetDisasterLocationCount());
		for (int32_t index = 0; index < pLayer->GetDisasterLocationCount() && index < 8; index++)
		{
			cISC4DisasterInstance* pInstance = nullptr;
			int x = 0;
			int z = 0;
			if (pLayer->GetDisasterLocationByIndex(index, &pInstance, x, z) && pInstance)
			{
				char ids[64];
				cISC4DisasterManager* pInstanceManager = pInstance->GetManager();
				sprintf_s(ids, "%08X/%08X", pInstance->GetID(), pInstanceManager ? pInstanceManager->GetID() : 0);
				line += std::string(" [") + ids + " phase " + std::to_string(pInstance->GetPhase()) + "]";
			}
		}
		for (size_t i = 0; i < kDisasterCount; i++)
		{
			cISC4DisasterManager* pManager = pLayer->GetDisasterManager(kDisasters[i].id);
			line += std::string(" ") + kDisasters[i].name + "=";
			if (pManager)
			{
				line += std::to_string(pManager->GetActiveInstanceCount());
			}
			else
			{
				line += "null";
			}
		}
		Log::Line(line);
	}
	for (size_t i = 0; i < kDisasterCount; i++)
	{
		int32_t count = 0;
		cISC4DisasterManager* pManager = pLayer->GetDisasterManager(kDisasters[i].id);
		if (pManager)
		{
			count = pManager->GetActiveInstanceCount();
		}
		if (!opened && count > disasterCounts[i])
		{
			ReportDisaster(kDisasters[i].name);
		}
		disasterCounts[i] = count;
	}
}

void GuardDialog::ReportDisaster(const std::string& disaster)
{
	Log::Line("A disaster started in the open city: " + disaster);
	if (disasterHandler)
	{
		disasterHandler(disaster);
	}
}

void GuardDialog::SetMeltdownHandler(MeltdownFunction handler)
{
	meltdownHandler = std::move(handler);
}

void GuardDialog::ReportMeltdown()
{
	Log::Line("A nuclear power plant exploded in the open city");
	if (meltdownHandler)
	{
		meltdownHandler();
	}
}

// Enacts the game's Nuclear Free Zone ordinance in the open city, when the player clicks the meltdown advice's link. It's made available
// first if the city doesn't have it yet.
void GuardDialog::DeclareNuclearFreeZone()
{
	cISC4AppPtr pApp;
	cISC4City* pCity = pApp->GetCity();
	if (!pCity)
	{
		return;
	}
	cISC4OrdinanceSimulator* pOrdinances = pCity->GetOrdinanceSimulator();
	if (!pOrdinances)
	{
		return;
	}

	if (!pOrdinances->IsOrdinanceAvailable(kNuclearFreeZoneOrdinance))
	{
		pOrdinances->SetOrdinanceAvailable(kNuclearFreeZoneOrdinance, true);
	}
	bool enacted = pOrdinances->SetOrdinanceOn(kNuclearFreeZoneOrdinance, true);
	Log::Line("Declared a Nuclear Free Zone: " + std::to_string(enacted) + ", on: " + std::to_string(pOrdinances->IsOrdinanceOn(kNuclearFreeZoneOrdinance)));
}

// Cancels the deals the last new deal advice was about, when the player clicks its Decline link. It's an ordinary cancellation, so it's
// final when the city is saved, and the other mayor hears about it then.
void GuardDialog::DeclineNeighborDeals()
{
	cISC4AppPtr pApp;
	cISC4City* pCity = pApp->GetCity();
	if (!pCity)
	{
		return;
	}
	cISC4NeighborsSimulator* pSimulator = reinterpret_cast<cISC4NeighborsSimulator*>(pCity->GetNeighborsSimulator());
	if (!pSimulator)
	{
		return;
	}

	int32_t cancelled = 0;
	{
		SC4List<cISC4NeighborDeal*> cityDeals;
		pSimulator->FindDealsAll(cityDeals);
		cityDeals.ForEach([&](cISC4NeighborDeal*& pDeal)
		{
			int32_t otherX = 0;
			int32_t otherZ = 0;
			pDeal->GetRegionCellOnOtherSideOfConnection(otherX, otherZ);
			if (IsInCity(otherX, otherZ, declinableDealsX, declinableDealsZ, declinableDealsSize) && std::find(declinableDeals.begin(), declinableDeals.end(), pDeal->GetType()) != declinableDeals.end())
			{
				pDeal->Cancel();
				cancelled++;
			}
		});
	}
	pSimulator->MarkDealsDirty();
	declinableDeals.clear();
	Log::Line("Declined " + std::to_string(cancelled) + " deals with the neighbour at " + std::to_string(declinableDealsX) + ", " + std::to_string(declinableDealsZ));
}

// Moves a copied deal's dates by the days between the neighbour's game and this one, as the game does when the city loads, since
// the neighbour's game may be months or years ahead or behind
void GuardDialog::ShiftDealDates(cISC4City* pCity, cISC4NeighborDeal* pDeal)
{
	cIGZDate* pNow = pCity->GetSimulator()->GetSimDate();
	cIGZDate* pDate = nullptr;
	if (!pNow || !pNow->Clone(&pDate) || !pDate)
	{
		return;
	}

	pDeal->GetCurrentDate(*pDate);
	int64_t delta = static_cast<int64_t>(pNow->DayNumber()) - static_cast<int64_t>(pDate->DayNumber());

	pDeal->GetStartDate(*pDate);
	pDate->Set(static_cast<uint32_t>(pDate->DayNumber() + delta));
	pDeal->SetStartDate(*pDate);
	pDeal->GetExpirationDate(*pDate);
	pDate->Set(static_cast<uint32_t>(pDate->DayNumber() + delta));
	pDeal->SetExpirationDate(*pDate);
	pDeal->GetSuspensionDate(*pDate);
	pDate->Set(static_cast<uint32_t>(pDate->DayNumber() + delta));
	pDeal->SetSuspensionDate(*pDate);
	pDeal->SetCurrentDate(*pNow);

	pDate->Release();
}

// Reloads the open city's neighbour at tile `x`, `z` from its savegame, which the launcher replaced. Returns false if the region has no
// city there (eg. it was founded after the region was loaded).
bool GuardDialog::ReloadNeighbor(int32_t x, int32_t z)
{
	cISC4AppPtr pApp;
	cISC4Region* pRegion = pApp->GetRegion();
	if (!pRegion)
	{
		return false;
	}

	// Only a city adjacent to the open one, which the neighbours simulator's list never has the open city in. Never the open city
	// itself: the game would shut down and delete its regional city while the city still uses it, and crash when it next saves.
	cISC4City* pCity = pApp->GetCity();
	cISC4NeighborsSimulator* pSimulator = nullptr;
	if (pCity)
	{
		pSimulator = reinterpret_cast<cISC4NeighborsSimulator*>(pCity->GetNeighborsSimulator());
	}
	if (!pSimulator)
	{
		return false;
	}
	bool adjacent = false;
	{
		SC4List<cISC4RegionalCity*> cities;
		pSimulator->GetAdjacentCities(cities, true);
		cities.ForEach([&](cISC4RegionalCity*& pAdjacent)
		{
			int32_t adjacentX = 0;
			int32_t adjacentZ = 0;
			if (pAdjacent && pAdjacent->GetPosition(adjacentX, adjacentZ) && adjacentX == x && adjacentZ == z)
			{
				adjacent = true;
			}
		});
	}
	if (!adjacent)
	{
		Log::Line("Not reloading the city at " + std::to_string(x) + ", " + std::to_string(z) + ", since it isn't a neighbour of the open city");
		return false;
	}

	// The pinned gzcom-dll declares these with cISC4RegionalCity*, where the game uses a pointer to its own reference-counted
	// holder of the regional city. The pointer GetCity returns is only passed back to ReloadCity, never used, so either works.
	cISC4RegionalCity* pNeighbor = pRegion->GetCity(static_cast<uint32_t>(x), static_cast<uint32_t>(z));
	if (!pNeighbor)
	{
		Log::Line("Unable to find the neighbour at " + std::to_string(x) + ", " + std::to_string(z));
		return false;
	}
	pRegion->ReloadCity(pNeighbor);	// returns nothing in the game, whatever the pinned header says

	// The game takes the city out of the region before reading its savegame again, and leaves it out if it can't read it
	if (!pRegion->GetCity(static_cast<uint32_t>(x), static_cast<uint32_t>(z)))
	{
		Log::Line("The neighbour at " + std::to_string(x) + ", " + std::to_string(z) + " couldn't be read back after reloading it, so it's missing from the region");
		return false;
	}
	Log::Line("Reloaded the neighbour at " + std::to_string(x) + ", " + std::to_string(z));
	return true;
}

bool GuardDialog::IsInCity(int32_t x, int32_t z, int32_t cityX, int32_t cityZ, int32_t size)
{
	return x >= cityX && x < cityX + size && z >= cityZ && z < cityZ + size;
}

// Whether the city saved at `path` is the one open in game
bool GuardDialog::IsOpenCity(const std::string& path)
{
	cISC4AppPtr pApp;
	if (!pApp || path.empty())
	{
		return false;
	}

	cISC4City* pCity = pApp->GetCity();
	if (!pCity)
	{
		return false;
	}

	cRZBaseString openPath;
	pCity->GetCitySaveFilePath(openPath);
	return Text::ToUtf8(openPath.ToChar()) == path;
}
