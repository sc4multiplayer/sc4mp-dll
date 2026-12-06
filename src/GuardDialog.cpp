#include "GuardDialog.h"
#include "ChatPanel.h"
#include "GZWinInterfaces.h"
#include "CrashGuard.h"
#include "Log.h"
#include "Text.h"

#include "cGZMessage.h"
#include "cGZPersistResourceKey.h"
#include "cIGZBuffer.h"
#include "cIGZCOM.h"
#include "cIGZFrameWork.h"
#include "cIGZWin.h"
#include "cIGZWinMgr.h"
#include "cISC4AdviceSubject.h"
#include "cISC4AdvisorSystem.h"
#include "cISC4App.h"
#include "cISC4City.h"
#include "cISC4Demand.h"
#include "cISC4DemandSimulator.h"
#include "cIGZMessageTarget2.h"
#include "cISCLua.h"
#include "SCLuaUtil.h"
#include "cISC4Simulator.h"
#include "cIGZDate.h"
#include "NeighborDeals.h"
#include "cISC4Region.h"
#include "cISC4RegionalCity.h"
#include "cIGZMessageServer2.h"
#include "cRZMessage2Standard.h"
#include "cISC4DisasterLayer.h"
#include "cRZAutoRefCount.h"
#include "cRZBaseString.h"
#include "cRZCOMDllDirector.h"
#include "GZCLSIDDefs.h"
#include "GZServPtrs.h"
#include "SC4String.h"
#include "SC4UI.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <iterator>
#include <list>
#include <map>
#include <vector>

// --- The service ---

// A random ID, which must not be used by any other plugin
static constexpr uint32_t kGuardDialogServiceID = 0x7B3E9AC0;

// --- Dialogs (the claimed city warning, the claim prompt and the launcher's alerts) ---

// The UI scripts in ui/ are packed into sc4mp-dll-ui.dat by tools/make-ui-dat.py. They all share this group, and each has its own
// instance. The notices below use the same group.
static constexpr uint32_t kDialogGroup = 0xC0E6A1C5;
static constexpr uint32_t kDialogInstance = 0x5D2C7E43;	// ui/GuardDialog.ui: the claimed city warning
static constexpr uint32_t kAlertInstance = 0x5D2C7E44;	// ui/AlertDialog.ui: the same dialog with one OK button, for the launcher's alerts
static constexpr uint32_t kClaimInstance = 0x5D2C7E46;	// ui/ClaimDialog.ui: the same dialog with "Claim it" and "Not now", for the prompt to claim the open city

// Window IDs inside the dialogs
static constexpr uint32_t kDialogID = 0x7B3E9AC1;
static constexpr uint32_t kTitleID = 0x7B3E9AC3;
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
static constexpr int32_t kTitleBandHeight = 34;	// the frame's title band, by which the warning is dragged

// Timing and limits
static constexpr ULONGLONG kPromptWait = 2000;	// a dialog of the game's this soon after the city opens (eg. to reconcile the edges) is answered first
static constexpr ULONGLONG kUICheckInterval = 250;	// how often it checks whether the game's UI is hidden, like the chat panel
static constexpr size_t kMaxAlerts = 3;	// a few failures in a row are shown one after another, not piled up

// --- Autosave and its notice ---

static constexpr uint32_t kAutosaveInstance = 0x5D2C7E45;	// ui/AutosaveDialog.ui: the notice shown while the city is autosaved
static constexpr uint32_t kAutosaveID = 0x7B3E9AE1;
static constexpr ULONGLONG kAutosaveNoticeLead = 300;	// milliseconds the notice is up before the game pauses to save, so it's drawn first
static constexpr ULONGLONG kAutosaveNoticeMinimum = 2000;	// milliseconds the notice stays up at least, so it can be read
static constexpr ULONGLONG kAutosaveNoticeMaximum = 60000;	// milliseconds it stays up at most, if the game never says it saved
static constexpr ULONGLONG kAutosaveStartWait = 3000;	// milliseconds the game has to start saving once asked, or it isn't saving (eg. saving is disabled)

// --- Region refresh notice ---

static constexpr uint32_t kRefreshInstance = 0x5D2C7E47;	// ui/RefreshDialog.ui: the notice shown while the launcher refreshes the regions
static constexpr uint32_t kRefreshID = 0x7B3E9AE5;
static constexpr uint32_t kRefreshPlateID = 0x7B3E9AE9;	// the plate in the middle, with the text and the bar
static constexpr uint32_t kRefreshTextID = 0x7B3E9AE7;
static constexpr uint32_t kRefreshBarID = 0x7B3E9AE8;
static constexpr int32_t kRefreshBarWidth = 288;	// the bar's width in ui/RefreshDialog.ui, when the refresh is done
static constexpr int32_t kRefreshBarMinimumWidth = 4;	// its image's width: the game draws the image wrong in a bar narrower than it
static constexpr ULONGLONG kRefreshNoticeMaximum = 300000;	// milliseconds the notice stays up without word from the launcher, in case it never says the refresh is over

// --- Playing now icons ---

static constexpr uint32_t kPlayingInstance = 0x5D2C7E48;	// ui/PlayingIcon.ui: the badge over a city another player has open right now
static constexpr uint32_t kPlayingID = 0x7B3E9AEA;
static constexpr uint32_t kPlayingImageID = 0x7B3E9AEB;	// the badge as it's normally drawn
static constexpr uint32_t kPlayingIdleImageID = 0x7B3E9AEC;	// the same badge, faded, for a city whose mayor is idle

// The window inside the region screen that draws the region and its cities (the game's cSC4WinRegionView). The icons go in it, like
// the game's own signposts over cities, so they're under the region screen's buttons and panels. Its ID is from the game's code.
static constexpr uint32_t kRegionViewID = 0x2BA6BB97;

// Where the region view draws a city. The pinned gzcom-dll has no way to ask the game where a city is on the screen, so this reads it
// from the region screen's own list of the cities it draws (found by decompiling the game: sc4-region-sync's notes on the region
// screen, https://github.com/mbworth/sc4-region-sync, and cSC4WinRegionScreen and cSC4WinRegionView in
// https://github.com/codingncaffeine/Open-City-Builder):
//  -> the region view is a flat picture of the whole region, the "map", scrolled by the region screen's scroll position, which the
//     game keeps as two numbers (floats) and rounds to whole pixels
//  -> the region screen keeps one record (0x80 bytes) per city, in a list from the first address to the second. A record has the
//     city's place in the region (x and z, in tiles, the same numbers the launcher sends) and its size (a city is 1, 2 or 4 tiles wide)
//  -> it also has where the bottom left of the city's picture is on the map, the picture itself, and the point in the picture the
//     game puts the city's name label on: the name is drawn just above that point, and the mayor's name just below it
//  -> so the icon goes over the label wherever the game draws it, for every size of city and however high its land is
//  -> all of these places are the ones in SimCity 4 1.1.641, the version every copy sold today has. Another version of the game, or a mod
//     that replaces the region screen, could keep something else there. So they're only read from a region screen whose first 4 bytes,
//     the address of the game's table of functions for that kind of window, are the address that version has. Otherwise the icons are
//     left out, rather than put in the wrong places or reading memory that isn't ours to read.
static constexpr uintptr_t kRegionScreenFunctionTable = 0x00AB9260;
static constexpr size_t kRegionScreenScrollXOffset = 0x178;
static constexpr size_t kRegionScreenScrollYOffset = 0x17C;
static constexpr float kMaxRegionScroll = 1000000.0f;	// far more than any region is wide, so a bigger number means it isn't the scroll position

// --- Region view refresh ---

// Reloading a city doesn't change its picture in the region view: the region screen makes the pictures from the savegames once, when
// it's made. So SC4MP draws a reloaded city's picture again the way the game's Delete City button draws a deleted city's tile, reading
// these places in the game's memory and calling the game's own functions below (found by decompiling the game: sc4-region-sync's notes
// on the region view's pictures, https://github.com/mbworth/sc4-region-sync/blob/master/docs/research/region-view-thumbnail-641.md,
// and cSC4WinRegionScreen in https://github.com/codingncaffeine/Open-City-Builder):
//  -> all of these places are the ones in SimCity 4 1.1.641, the version every copy sold today has. Another version of the game, or a
//     mod that replaces the region screen, could have anything there
//  -> so nothing is read or called there unless the first 4 bytes of the region screen and of the region view in it, the addresses of
//     the game's tables of functions for those kinds of windows, are the ones that version has. Otherwise the picture is left as it was
//     until the region view opens again, as without SC4MP
//  -> the region screen keeps the region view at 0xE0, and one record (0x80 bytes) per city, in a list from the first address to the
//     second. A record has the city's place in the region (x and z, in tiles, the same numbers the launcher sends), its size (a city
//     is 1, 2 or 4 tiles wide), and its pictures: the one the view draws and its mask (which of its pixels are the city), then the
//     transportation view's picture and its mask
static constexpr uintptr_t kRegionViewFunctionTable = 0x00AB9658;
static constexpr size_t kRegionScreenViewOffset = 0xE0;
static constexpr size_t kRegionScreenCitiesOffset = 0x118;	// the address of the first city's record
static constexpr size_t kRegionScreenCitiesEndOffset = 0x11C;	// the address just after the last one
static constexpr size_t kRegionCitySize = 0x80;
static constexpr size_t kMaxRegionCities = 16384;	// far more cities than any region has, so a longer list means it isn't the list
static constexpr size_t kRegionCityXOffset = 0x08;
static constexpr size_t kRegionCityZOffset = 0x0C;
static constexpr size_t kRegionCityMapXOffset = 0x10;	// a float, the picture's left side on the map
static constexpr size_t kRegionCityMapYOffset = 0x14;	// a float, the picture's bottom on the map
static constexpr size_t kRegionCitySizeOffset = 0x18;	// one byte: 0, 1 or 2, for a city 1, 2 or 4 tiles wide
static constexpr size_t kRegionCityPictureOffset = 0x1C;	// four cIGZBuffer pointers: the picture, its mask, the transportation view's picture and its mask
static constexpr size_t kRegionCityLabelXOffset = 0x68;	// where the label goes, in pixels from the picture's top left corner
static constexpr size_t kRegionCityLabelYOffset = 0x6C;
static constexpr int32_t kMaxRegionCityPicture = 4096;	// far bigger than any city's picture, in pixels

// How far above the label's point the icon's bottom goes, in pixels: about the height of the city's name, which is drawn just above
// that point, so the icon sits on top of the name instead of covering it. The name's font is the game's, so its exact height isn't known.
static constexpr int32_t kPlayingIconLabelGap = 16;

// The game's own functions, at these places in 1.1.641, that the Delete City button calls for a city's record, and the one the region
// screen reads a city's pictures from its savegame with when it's made:
//  -> SetDefaultPictures(screen, record): puts the default pictures for a city of its size on the record, as for a deleted city
//  -> LoadCityPictures(path, picture, mask, transportation picture, its mask): reads them from the savegame at `path`, each with a
//     reference for the caller to release. It returns 0 if it can't read the first one
//  -> RebuildCityPictures(screen, record): makes what the view draws from them. They're replaced by copies fitted to the city's place
//     on the map, the mask is put into the picture, and the shape the mouse is checked against and the name label's point are worked
//     out again
//  -> UpdateViewCity(view, record): makes the view draw every tile again, and puts the city's airport and seaport icons on it again
//  -> UpdateRegionPopulation(screen): the region's total population, which the city's new population changes
using SetDefaultPicturesFunction = void(__thiscall*)(void* pScreen, void* pRecord);
using LoadCityPicturesFunction = uint8_t(__cdecl*)(const cIGZString* pPath, cIGZBuffer** ppPicture, cIGZBuffer** ppMask, cIGZBuffer** ppTransportationPicture, cIGZBuffer** ppTransportationMask);
using RebuildCityPicturesFunction = void(__thiscall*)(void* pScreen, void* pRecord);
using UpdateViewCityFunction = void(__thiscall*)(void* pView, void* pRecord);
using UpdateRegionPopulationFunction = void(__thiscall*)(void* pScreen);
static constexpr uintptr_t kSetDefaultPictures = 0x007ABB80;
static constexpr uintptr_t kLoadCityPictures = 0x005DDA40;
static constexpr uintptr_t kRebuildCityPictures = 0x007AE510;
static constexpr uintptr_t kUpdateViewCity = 0x007B5430;
static constexpr uintptr_t kUpdateRegionPopulation = 0x007AEC00;

// --- Advisor advice ---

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

// How long each kind of advice waits before it's shown again, so a neighbour saving again and again doesn't keep bringing up advisors
static constexpr ULONGLONG kAdviceCooldown = 2 * 60 * 1000;

// The game's advice subject, which is where an advice's links jump to (its class and interface, from the game's own code)
static constexpr uint32_t kSC4AdviceSubjectClassID = 0x6A26D049;
static constexpr uint32_t kSC4AdviceSubjectIID = 0x6A26D050;

// --- Neighbour connections and deals ---

// The message the game sends when the player finishes "Reconcile Edges". We send it ourselves because, when its third number is 1,
// the game builds the open city's side of every road, rail, pipe and power line its neighbours bring to the border, the same work
// it does when a city loads. (Found by decompiling the game.)
static constexpr uint32_t kSC4MessageRegionalCityChanged = 0xCA63D517;

// The two flag bits the game sets on a deal that was cancelled or ran out (the launcher reads the same ones from savegames). We don't
// know which bit means which, so either one counts as ended. Ended deals are skipped: the game removes them at the end of the month,
// and a new deal of the same type takes their place, so they must not count as the deal the city has.
static constexpr int32_t kDealEndedFlags = 0x4 | 0x40;

// --- Regional demand ---

// The message the neighbours simulator posts when a connection to a neighbour is built (or 0xEA0D163E when one is removed). The
// demand simulator then counts the neighbours again: it adds what the connected neighbours have now, and takes away what the ones
// it counted last time have now. It's the only time the game counts them again after the city opens (each month it only adds its
// own guess of how much they grew). Found by decompiling the game, which reads nothing else from the message.
static constexpr uint32_t kSC4MessageNeighborConnectionCreated = 0x8A0D15DA;

// Where the game keeps the neighbours' share of each kind of demand: GetDemand(kind, kRegionalDemandIndex). GetDemand(kind, 0) is
// the city's own share, which the game saves as the city's population, so the DLL only ever reads how the neighbours count from it.
static constexpr uint32_t kRegionalDemandIndex = 0x10000;

// The kinds of demand the game counts the neighbours in: the 12 R, C and I groups, then the 27 kinds of workers and jobs it works
// out from them, as found and checked in game by sc4-region-sync (docs/OPEN-QUESTIONS.md, Q19). They're only used to log what
// changed, since the game's own count covers every kind it has, including any a mod adds.
static constexpr uint32_t kRegionalDemandKinds[] = {
	0x1010, 0x1020, 0x1030,	// R$, R$$, R$$$
	0x3110, 0x3120, 0x3130,	// CS$, CS$$, CS$$$
	0x3320, 0x3330,	// CO$$, CO$$$
	0x4100, 0x4200, 0x4300, 0x4400,	// I-R, I-D, I-M, I-HT
	0x1011, 0x1021, 0x1031,
	0x2010, 0x2020, 0x2030,
	0x2111, 0x2112, 0x2113, 0x2114,
	0x2121, 0x2122, 0x2123, 0x2124,
	0x2131, 0x2132, 0x2133, 0x2134,
	0x3111, 0x3121, 0x3131, 0x3321, 0x3331,
	0x4101, 0x4201, 0x4301, 0x4401,
};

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

// Calls `function` in a guard, and if it faults, tells the player that SC4MP skipped it instead of letting the game crash
template <typename Function>
bool GuardDialog::GuardedCall(const char* what, Function& function)
{
	if (CrashGuard::Call(what, function))
	{
		return true;
	}
	// The game's code stopped halfway, so the city may be left half-changed (eg. a deal half added). Saving it could keep that for
	// good and send it to the server, so the autosave is off for this city, and the player is told how to be safe.
	autosavePath.clear();
	autosaveNow = false;
	PostAlert("SC4MP", std::string("Something went wrong while ") + what + ", so SC4MP skipped it.\n\n"
		"To be safe, SC4MP won't autosave this city. Go back to the region without saving, then open the city again.\n\n"
		"Please send SC4MP.log (next to the SC4MP DLL) to the SC4MP team.");
	return false;
}

// game.sc4mp_decline_deals(), which the new deal advice's Decline link runs
static int32_t DeclineNeighborDealsCommand(lua_State* pState)
{
	if (spGuardDialog)
	{
		auto decline = [&]() { spGuardDialog->DeclineNeighborDeals(); };
		spGuardDialog->GuardedCall("declining the neighbours' deals", decline);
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

void GuardDialog::SetRegionScreenFunction(RegionScreenFunction function)
{
	getRegionScreen = std::move(function);
}

void GuardDialog::Stop()
{
	if (!started)
	{
		return;
	}

	Detach();
	HideAutosaveNotice();
	HideRefreshNotice();
	HidePlayingNow();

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

void GuardDialog::PostRegionCitySaved(const std::string& region, int32_t x, int32_t z)
{
	std::lock_guard<std::mutex> lock(inboxMutex);

	for (const SavedRegionCity& waiting : savedRegionCities)
	{
		if (waiting.region == region && waiting.x == x && waiting.z == z)
		{
			return;	// already waiting, eg. saved again before the region view could be refreshed
		}
	}

	SavedRegionCity city;
	city.region = region;
	city.x = x;
	city.z = z;
	savedRegionCities.push_back(city);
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

void GuardDialog::PostRefresh(const std::string& text, int32_t percent)
{
	std::lock_guard<std::mutex> lock(inboxMutex);

	postedRefresh = std::make_pair(text, percent);	// only the latest matters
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

// The neighbours simulator of `pCity` (which must not be null). The pinned gzcom-dll says GetNeighborsSimulator returns a plain
// number (intptr_t), because it has no type for the simulator. The game really returns a pointer to it, so we turn the number
// back into a pointer of the type NeighborDeals.h declares. The result may be null, so each caller checks it.
static cISC4NeighborsSimulator* GetNeighborsSimulator(cISC4City* pCity)
{
	return reinterpret_cast<cISC4NeighborsSimulator*>(pCity->GetNeighborsSimulator());
}

// One kind of demand the game counts the open city's neighbours in (see kRegionalDemandKinds)
struct RegionalDemand
{
	uint32_t kind = 0;
	bool supply = true;	// whether the neighbours count as supply (eg. workers for the city's jobs), or as demand (eg. jobs for its workers)
	float value = 0;	// what the game counts for the neighbours, with what it adds on its next tick
	float counted = 0;	// what the connected neighbours have, as the game counts it (see SumConnectedNeighbors)
	float saved = 0;	// what the connected neighbours have in their savegames
};

// The open city's demand that comes from its neighbours, for each kind in kRegionalDemandKinds that the game counts them in.
// `pCity` must not be null.
static std::vector<RegionalDemand> ReadRegionalDemand(cISC4City* pCity)
{
	std::vector<RegionalDemand> demands;
	cISC4DemandSimulator* pDemandSimulator = pCity->GetDemandSimulator();
	if (!pDemandSimulator)
	{
		return demands;
	}

	for (uint32_t kind : kRegionalDemandKinds)
	{
		// The city's own share says how the neighbours count, as the game reads it. GetDemand doesn't add a reference, so neither
		// is released.
		cISC4Demand* pOwn = pDemandSimulator->GetDemand(kind, 0);
		cISC4Demand* pRegional = pDemandSimulator->GetDemand(kind, kRegionalDemandIndex);
		if (!pOwn || !pRegional)
		{
			continue;
		}

		// What the game adds waits as new supply (or demand) until its next tick, so it's read too, as the game does when it counts
		RegionalDemand demand;
		demand.kind = kind;
		uint32_t regionUse = pOwn->GetRegionUse();
		if (regionUse == 1)
		{
			demand.value = pRegional->QuerySupplyValue() + pRegional->QueryNewSupply();
		}
		else if (regionUse == 2)
		{
			demand.supply = false;
			demand.value = pRegional->QueryDemandValue() + pRegional->QueryNewDemand();
		}
		else
		{
			continue;	// the game doesn't count the neighbours in this kind
		}
		demands.push_back(demand);
	}
	return demands;
}

// Adds up what the open city's neighbours have of each kind in `demands`, the way the game does: over the established cities
// connected to the open one, directly or through other cities, and not the open city itself. `counted` is what the game counts,
// which includes its own guess of how much a neighbour grew since it was saved, and `saved` is what the neighbour's savegame says.
// Returns how many cities that is. `pCity` must not be null.
static int32_t SumConnectedNeighbors(cISC4City* pCity, std::vector<RegionalDemand>& demands)
{
	cISC4NeighborsSimulator* pSimulator = GetNeighborsSimulator(pCity);
	cISC4AppPtr pApp;
	if (!pSimulator || !pApp)
	{
		return 0;
	}
	cISC4RegionalCity* pOpenCity = pApp->GetRegionalCity();

	int32_t count = 0;
	SC4List<cISC4RegionalCity*> cities;
	pSimulator->GetAllConnectedCities(cities, false);
	cities.ForEach([&](cISC4RegionalCity*& pNeighbor)
	{
		if (!pNeighbor || pNeighbor == pOpenCity)
		{
			return;
		}
		count++;
		for (RegionalDemand& demand : demands)
		{
			demand.counted += static_cast<float>(pNeighbor->GetExtrapolatedPopulation(demand.kind));
			demand.saved += static_cast<float>(pNeighbor->GetPopulation(demand.kind));
		}
	});
	return count;
}

// A kind of regional demand for the log, eg. "0x1010 (supply)"
static std::string RegionalDemandText(const RegionalDemand& demand)
{
	char text[32]{};
	if (demand.supply)
	{
		std::snprintf(text, sizeof(text), "0x%04X (supply)", demand.kind);
	}
	else
	{
		std::snprintf(text, sizeof(text), "0x%04X (demand)", demand.kind);
	}
	return text;
}

// A number of people or jobs for the log, rounded to a whole one
static std::string WholeNumber(float value)
{
	char text[32]{};
	std::snprintf(text, sizeof(text), "%.0f", value);
	return text;
}

// Whether two numbers of people or jobs are the same, give or take the rounding in the game's sums, which are kept as floats
static bool IsSameNumber(float a, float b)
{
	return std::fabs(a - b) < (std::max)(1.0f, std::fabs(b) / 100000.0f);
}

// Logs whether the game counted the open city's neighbours in its demand the way the DLL reads them. When the city opens, the game
// sets each kind to what the connected neighbours have, so they should match. If they don't, the DLL reads the game wrong (eg. a
// function at the wrong place in the pinned gzcom-dll), and what it logs after reloading a neighbour can't be trusted either.
static void LogRegionalDemandAtLoad()
{
	cISC4AppPtr pApp;
	cISC4City* pCity = nullptr;
	if (pApp)
	{
		pCity = pApp->GetCity();
	}
	if (!pCity || !pCity->GetEstablished())
	{
		return;	// neighbours are only reloaded in an established city
	}

	std::vector<RegionalDemand> demands = ReadRegionalDemand(pCity);
	int32_t cities = SumConnectedNeighbors(pCity, demands);
	size_t matching = 0;
	for (const RegionalDemand& demand : demands)
	{
		if (IsSameNumber(demand.value, demand.counted))
		{
			matching++;
			continue;
		}
		Log::Line("Regional demand " + RegionalDemandText(demand) + " is " + WholeNumber(demand.value) + " at city load, but the connected neighbours have " + WholeNumber(demand.counted));
	}
	Log::Line("Regional demand at city load: " + std::to_string(matching) + " of " + std::to_string(demands.size()) + " kinds match what the " + std::to_string(cities) + " connected neighbours have");
}

// Saves the open city when it's due (see `PostAutosave`): after enough time with it open, paused or not (players build while it's paused), and only while nothing modal (eg. a
// dialog of the game's) is open and there's no disaster, since the game can't save then.
//
// An autosave goes through these steps, one or more frames apart. The fields say which step it's at:
//   1. Waiting: until it's due (`autosavePlayed` reaches `autosaveInterval`, or `autosaveNow` is set).
//   2. Notice shown: our notice goes up first, because the game doesn't draw while it saves (`autosaveSaveAt` is when to save).
//   3. Save asked: the game is asked to save (`autosaveSaving` is set, and `autosaveRequestedAt` is when it was asked).
//   4. Game saving: the game says it started (CitySaving clears `autosaveRequestedAt`). If it doesn't start within
//      kAutosaveStartWait, it isn't going to, and the notice is hidden.
//   5. Done: the game says it saved (CitySaved clears `autosaveSaving` and sets `autosaveNoticeHideAt`).
//   6. Notice hidden: once it has been up long enough to read (OnTick, at `autosaveNoticeHideAt`).
void GuardDialog::Autosave()
{
	ULONGLONG now = GetTickCount64();
	ULONGLONG elapsed = 0;
	if (autosaveLastTick)
	{
		elapsed = now - autosaveLastTick;
	}
	autosaveLastTick = now;

	if (autosavePath.empty() || !IsOpenCity(autosavePath))
	{
		return;
	}

	cISC4AppPtr pApp;
	cISC4City* pCity = nullptr;
	if (pApp)
	{
		pCity = pApp->GetCity();
	}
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
			// First false: don't show the game's "City saved" message, since we show our own notice. Second false: a full save that
			// also updates the city's picture in the region view, like Ctrl+S.
			pApp->RequestSaveCity(false, false);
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

	if (autosaveNow)
	{
		Log::Line("Saving the city to claim it");
	}
	else
	{
		Log::Line("Autosaving the city");
	}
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

	cIGZWin* pNewParent = nullptr;
	if (getParent)
	{
		pNewParent = getParent();
	}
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
	Log::Line("Showing the autosave notice");
}

// Shows the region refresh notice in the middle of the view (see ui/RefreshDialog.ui), or updates it if it's already up, with `text`
// and the bar at `percent`
void GuardDialog::ShowRefreshNotice(const std::string& text, int32_t percent)
{
	refreshUpdated = GetTickCount64();

	bool created = false;
	if (!pRefreshWin)
	{
		cIGZWin* pNewParent = nullptr;
		if (getParent)
		{
			pNewParent = getParent();
		}
		if (!pNewParent)
		{
			return;
		}

		cGZPersistResourceKey key(0x00000000, kDialogGroup, kRefreshInstance);
		cIGZWin* pNewWin = nullptr;
		if (!SC4UI::CreateWindowFromScript(key, pNewParent, kRefreshID, GZIID_cIGZWin, reinterpret_cast<void**>(&pNewWin)) || !pNewWin)
		{
			if (pNewWin)
			{
				pNewWin->Release();
			}
			Log::Line("Unable to create the refresh notice. Is sc4mp-dll-ui.dat in the Plugins folder?");
			return;
		}

		pRefreshParent = pNewParent;
		pRefreshParent->AddRef();
		pRefreshWin = pNewWin;

		// The notice covers the whole view and its window proc (this) keeps the mouse, so nothing else can be clicked while the
		// regions refresh: a click on the region could open a city that's about to be replaced.
		pRefreshWin->SetW(pRefreshParent->GetW());
		pRefreshWin->SetH(pRefreshParent->GetH());
		cRZAutoRefCount<cIGZWinGen> pWinGen;
		if (pRefreshWin->QueryInterface(kGZIID_cIGZWinGen, pWinGen.AsPPVoid()))
		{
			pWinGen->SetWinProc(this);
		}

		// The plate goes in the middle, like the launcher's refresh window. It's moved before the notice is added to the view, so
		// its parts are laid out there from the start: moved after, the bar was drawn for a moment where it was before the move.
		// The pinned gzcom-dll's GZWinMoveTo moves by an offset (see GZWinInterfaces.h).
		cRZAutoRefCount<cIGZWin> pPlate;
		if (pRefreshWin->GetChildAs(kRefreshPlateID, GZIID_cIGZWin, pPlate.AsPPVoid()))
		{
			int32_t dx = (pRefreshWin->GetW() - pPlate->GetW()) / 2 - pPlate->GetL();
			int32_t dy = (pRefreshWin->GetH() - pPlate->GetH()) / 2 - pPlate->GetT();
			pPlate->GZWinMoveTo(dx, dy);
		}

		pRefreshParent->ChildAdd(pRefreshWin);
		created = true;
	}

	cRZAutoRefCount<cIGZWin> pPlate;
	if (!pRefreshWin->GetChildAs(kRefreshPlateID, GZIID_cIGZWin, pPlate.AsPPVoid()))
	{
		return;	// an old sc4mp-dll-ui.dat, without the plate
	}

	cRZAutoRefCount<cIGZWinText> pText;
	if (pPlate->GetChildAs(kRefreshTextID, kGZIID_cIGZWinText, pText.AsPPVoid()))
	{
		pText->SetCaption(cRZBaseString(text));
	}

	// The bar's width follows how far the refresh is, and it has no width while the launcher can't tell yet (eg. before it knows how much
	// there is to download). It's never hidden and shown again, since the game drew it for a moment in the wrong place when it was shown.
	int32_t barWidth = 0;
	if (percent > 0)
	{
		if (percent > 100)
		{
			percent = 100;
		}
		barWidth = kRefreshBarWidth * percent / 100;
		if (barWidth < kRefreshBarMinimumWidth)
		{
			barWidth = 0;	// too little to show yet
		}
	}
	cRZAutoRefCount<cIGZWin> pBar;
	if (pPlate->GetChildAs(kRefreshBarID, GZIID_cIGZWin, pBar.AsPPVoid()))
	{
		pBar->SetW(barWidth);
	}

	if (created)
	{
		pRefreshWin->PullToFront();
		pRefreshWin->ShowWindow();
		Log::Line("Showing the refresh notice");
	}
	pRefreshWin->InvalidateSelfAndParents();
}

void GuardDialog::HideRefreshNotice()
{
	if (pRefreshWin)
	{
		cRZAutoRefCount<cIGZWinGen> pWinGen;
		if (pRefreshWin->QueryInterface(kGZIID_cIGZWinGen, pWinGen.AsPPVoid()))
		{
			pWinGen->SetWinProc(nullptr);
		}

		if (pRefreshParent)
		{
			pRefreshParent->ChildDelete(pRefreshWin);
			pRefreshParent->InvalidateSelf();
		}
		pRefreshWin->Release();
		pRefreshWin = nullptr;
	}
	if (pRefreshParent)
	{
		pRefreshParent->Release();
		pRefreshParent = nullptr;
	}
}

// Whether `pScreen` is the region screen of the game version the places in it were found in (see kRegionScreenFunctionTable)
static bool IsKnownRegionScreen(cIGZWin* pScreen)
{
	if (!pScreen)
	{
		return false;
	}
	return *reinterpret_cast<const uintptr_t*>(pScreen) == kRegionScreenFunctionTable;
}

// Reads how far the region view is scrolled, in whole pixels, from the region screen (see kRegionScreenScrollXOffset). Returns false,
// without reading it, if `pScreen` isn't the region screen of the game version it was found in.
static bool GetRegionScroll(cIGZWin* pScreen, int32_t& x, int32_t& y)
{
	if (!IsKnownRegionScreen(pScreen))
	{
		return false;
	}

	const uint8_t* pBytes = reinterpret_cast<const uint8_t*>(pScreen);
	float scrollX = *reinterpret_cast<const float*>(pBytes + kRegionScreenScrollXOffset);
	float scrollY = *reinterpret_cast<const float*>(pBytes + kRegionScreenScrollYOffset);
	if (!std::isfinite(scrollX) || !std::isfinite(scrollY) || std::fabs(scrollX) > kMaxRegionScroll || std::fabs(scrollY) > kMaxRegionScroll)
	{
		return false;
	}

	x = static_cast<int32_t>(std::floor(scrollX + 0.5f));
	y = static_cast<int32_t>(std::floor(scrollY + 0.5f));
	return true;
}

// Finds the region screen's list of city records (see kRegionScreenCitiesOffset). Returns false if `pScreen` isn't the region screen
// of the game version it was found in, or the list doesn't look like one, so nothing is read from it.
static bool GetRegionCities(cIGZWin* pScreen, uint8_t*& pCities, size_t& count)
{
	if (!IsKnownRegionScreen(pScreen))
	{
		return false;
	}

	const uint8_t* pBytes = reinterpret_cast<const uint8_t*>(pScreen);
	uintptr_t first = *reinterpret_cast<const uintptr_t*>(pBytes + kRegionScreenCitiesOffset);
	uintptr_t end = *reinterpret_cast<const uintptr_t*>(pBytes + kRegionScreenCitiesEndOffset);
	// Both are 0 in a region without cities
	if ((first == 0 && end != 0) || end < first || (end - first) % kRegionCitySize != 0 || (end - first) / kRegionCitySize > kMaxRegionCities)
	{
		return false;
	}

	pCities = reinterpret_cast<uint8_t*>(first);
	count = (end - first) / kRegionCitySize;
	return true;
}

void GuardDialog::PostPlaying(bool reset, const std::string& region, int32_t x, int32_t z, bool idle)
{
	std::lock_guard<std::mutex> lock(inboxMutex);

	postedPlayingChanged = true;
	if (reset)
	{
		postedPlaying.clear();
		return;
	}

	PlayingCity city;
	city.region = region;
	city.x = x;
	city.z = z;
	city.idle = idle;
	postedPlaying.push_back(city);
}

void GuardDialog::ShowPlayingNow(cIGZWin* pRegionScreen)
{
	HidePlayingNow();
	if (!started || !pRegionScreen)
	{
		return;
	}

	int32_t scrollX = 0;
	int32_t scrollY = 0;
	if (!GetRegionScroll(pRegionScreen, scrollX, scrollY))
	{
		char found[16]{};
		std::snprintf(found, sizeof(found), "%08X", static_cast<uint32_t>(*reinterpret_cast<const uintptr_t*>(pRegionScreen)));
		Log::Line(std::string("The region screen isn't the one SC4MP knows (") + found + "), eg. another version of the game, so the playing now icons are off");
		return;
	}

	cIGZWin* pView = pRegionScreen->GetChildWindowFromIDRecursive(kRegionViewID);
	if (!pView)
	{
		Log::Line("Unable to find the region view, so the playing now icons are off");
		return;
	}

	// Kept, so the icons can be taken out of the view even after the game starts tearing it down
	pPlayingScreen = pRegionScreen;
	pPlayingScreen->AddRef();
	pPlayingView = pView;
	pPlayingView->AddRef();

	// Made on the next frame, from the latest list the launcher sent (it sends it again for the new region too)
	std::lock_guard<std::mutex> lock(inboxMutex);
	postedPlayingChanged = true;
}

void GuardDialog::HidePlayingNow()
{
	RemovePlayingIcons();
	if (pPlayingView)
	{
		pPlayingView->Release();
		pPlayingView = nullptr;
	}
	if (pPlayingScreen)
	{
		pPlayingScreen->Release();
		pPlayingScreen = nullptr;
	}
}

// Puts an icon over each city in `cities` that's in the region shown, in place of the ones there were
void GuardDialog::MakePlayingIcons(const std::vector<PlayingCity>& cities)
{
	RemovePlayingIcons();
	if (!pPlayingView)
	{
		return;
	}

	// Where each icon goes on the region map, from the region screen's own record of the city (see kRegionScreenCitiesOffset). In a
	// guard, since the records are read from the game's memory, the city's picture is asked for its height, and GetDirectoryName's string
	// is read by its layout (see below), so a fault there skips the icons instead of crashing the game.
	std::vector<PlayingIcon> found;
	bool recordsKnown = true;
	auto findCities = [&]()
	{
		cISC4AppPtr pApp;
		cISC4Region* pRegion = nullptr;
		if (pApp)
		{
			pRegion = pApp->GetRegion();
		}
		if (!pRegion)
		{
			return;
		}

		// The launcher names a region by its folder, as the server does (eg. "Hills"). The game's GetDirectoryName gives the same folder
		// name, while its name for the region has the launcher's "[SC4MP] " in front. GetDirectoryName really returns the game's own
		// string, which starts like a cIGZString, as the pinned gzcom-dll's SC4String says (and sc4-region-census reads it the same way).
		// Only the part after the last slash is kept, in case it's ever a longer path.
		SC4String* pDirectory = pRegion->GetDirectoryName();
		if (!pDirectory)
		{
			return;
		}
		std::string region = Text::ToUtf8(pDirectory->AsIGZString()->ToChar());
		size_t slash = region.find_last_of("\\/");
		if (slash != std::string::npos)
		{
			region = region.substr(slash + 1);
		}

		uint8_t* pCities = nullptr;
		size_t cityCount = 0;
		if (!GetRegionCities(pPlayingScreen, pCities, cityCount))
		{
			recordsKnown = false;
			return;
		}

		for (const PlayingCity& city : cities)
		{
			if (city.x < 0 || city.z < 0 || city.region != region)
			{
				continue;
			}

			// The launcher's tile may be any of a large city's tiles, so the record is the one whose square of tiles has it
			const uint8_t* pRecord = nullptr;
			for (size_t i = 0; i < cityCount; i++)
			{
				const uint8_t* pCandidate = pCities + i * kRegionCitySize;
				int32_t cityX = *reinterpret_cast<const int32_t*>(pCandidate + kRegionCityXOffset);
				int32_t cityZ = *reinterpret_cast<const int32_t*>(pCandidate + kRegionCityZOffset);
				uint8_t size = pCandidate[kRegionCitySizeOffset];
				if (size > 2)
				{
					recordsKnown = false;
					return;
				}
				int32_t width = 1 << size;
				if (city.x >= cityX && city.x < cityX + width && city.z >= cityZ && city.z < cityZ + width)
				{
					pRecord = pCandidate;
					break;
				}
			}
			if (!pRecord)
			{
				Log::Line("Unable to find the city at " + std::to_string(city.x) + ", " + std::to_string(city.z) + " in the region, so it has no playing now icon");
				continue;
			}

			// The label's point on the map, as the view works it out: the picture's bottom left corner is at the record's place, rounded
			// down to whole pixels, and the label's point is counted from the picture's top left corner
			float mapX = *reinterpret_cast<const float*>(pRecord + kRegionCityMapXOffset);
			float mapY = *reinterpret_cast<const float*>(pRecord + kRegionCityMapYOffset);
			cIGZBuffer* pPicture = *reinterpret_cast<cIGZBuffer* const*>(pRecord + kRegionCityPictureOffset);
			int32_t labelX = *reinterpret_cast<const int32_t*>(pRecord + kRegionCityLabelXOffset);
			int32_t labelY = *reinterpret_cast<const int32_t*>(pRecord + kRegionCityLabelYOffset);
			if (!std::isfinite(mapX) || !std::isfinite(mapY) || std::fabs(mapX) > kMaxRegionScroll || std::fabs(mapY) > kMaxRegionScroll || !pPicture)
			{
				recordsKnown = false;
				return;
			}
			int32_t height = pPicture->Height();
			if (height < 1 || height > kMaxRegionCityPicture || labelX < 0 || labelX > kMaxRegionCityPicture || labelY < 0 || labelY > height)
			{
				recordsKnown = false;
				return;
			}

			PlayingIcon icon;
			icon.mapX = std::floor(mapX) + static_cast<float>(labelX);
			icon.mapY = std::floor(mapY) - static_cast<float>(height) + static_cast<float>(labelY - kPlayingIconLabelGap);
			icon.idle = city.idle;

			// Two players in the same city get one icon (the same city always gives the same point), which is only faded if they're both idle
			bool placed = false;
			for (PlayingIcon& other : found)
			{
				if (other.mapX == icon.mapX && other.mapY == icon.mapY)
				{
					other.idle = other.idle && icon.idle;
					placed = true;
				}
			}
			if (!placed)
			{
				found.push_back(icon);
			}
		}
	};
	if (!CrashGuard::Call("finding the cities other players have open", findCities))
	{
		return;
	}
	if (!recordsKnown)
	{
		Log::Line("The region screen's list of cities isn't the one SC4MP knows, so the playing now icons are off");
		return;
	}

	for (PlayingIcon& icon : found)
	{
		cGZPersistResourceKey key(0x00000000, kDialogGroup, kPlayingInstance);
		cIGZWin* pNewWin = nullptr;
		if (!SC4UI::CreateWindowFromScript(key, pPlayingView, kPlayingID, GZIID_cIGZWin, reinterpret_cast<void**>(&pNewWin)) || !pNewWin)
		{
			if (pNewWin)
			{
				pNewWin->Release();
			}
			Log::Line("Unable to create a playing now icon. Is sc4mp-dll-ui.dat in the Plugins folder?");
			break;
		}

		pPlayingView->ChildAdd(pNewWin);
		icon.pWin = pNewWin;
		playingIcons.push_back(icon);

		// The faded badge is a second image in the same window, shown instead of the normal one
		if (icon.idle)
		{
			cIGZWin* pImage = pNewWin->GetChildWindowFromID(kPlayingImageID);
			cIGZWin* pIdleImage = pNewWin->GetChildWindowFromID(kPlayingIdleImageID);
			if (pImage && pIdleImage)
			{
				pImage->HideWindow();
				pIdleImage->ShowWindow();
			}
		}
	}

	// In place before they're first drawn
	PlacePlayingIcons();
	if (!playingIcons.empty())
	{
		Log::Line("Showing " + std::to_string(playingIcons.size()) + " playing now icons");
	}
}

// Moves the icons to where their cities are now, called every frame, so they follow the region view as it scrolls
void GuardDialog::PlacePlayingIcons()
{
	if (playingIcons.empty())
	{
		return;
	}

	int32_t scrollX = 0;
	int32_t scrollY = 0;
	if (!GetRegionScroll(pPlayingScreen, scrollX, scrollY))
	{
		return;
	}

	// The pinned gzcom-dll's GZWinMoveTo moves a window by an offset (see GZWinInterfaces.h)
	for (const PlayingIcon& icon : playingIcons)
	{
		int32_t left = static_cast<int32_t>(std::floor(icon.mapX + 0.5f)) - scrollX - icon.pWin->GetW() / 2;
		int32_t top = static_cast<int32_t>(std::floor(icon.mapY + 0.5f)) - scrollY - icon.pWin->GetH();
		int32_t dx = left - icon.pWin->GetL();
		int32_t dy = top - icon.pWin->GetT();
		if (dx != 0 || dy != 0)
		{
			icon.pWin->GZWinMoveTo(dx, dy);
		}
	}
}

void GuardDialog::RemovePlayingIcons()
{
	for (const PlayingIcon& icon : playingIcons)
	{
		if (pPlayingView)
		{
			pPlayingView->ChildDelete(icon.pWin);
		}
		icon.pWin->Release();
	}
	if (!playingIcons.empty() && pPlayingView)
	{
		pPlayingView->InvalidateSelf();
	}
	playingIcons.clear();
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
	autosavePath.clear();	// until the launcher says the city is the player's
	autosaveSaveAt = 0;
	autosaveSaving = false;
	autosaveRequestedAt = 0;
	autosaveNow = false;	// eg. "Claim it" was clicked in the last city, which closed before it was saved
	HideAutosaveNotice();
	warnedPath.clear();
	renamedPath.clear();
	syncFailed = false;	// what failed was for the city that was open before
	registeredAdvisorSystem = nullptr;	// the new city's advisor system may be at the same address as the last one's, but needs the command added again
	declinableDeals.clear();	// the last city's
	regionalDemandCheckPath.clear();	// the last city's
	regionalDemandToCheck.clear();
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

	auto checkDemand = [&]() { LogRegionalDemandAtLoad(); };
	GuardedCall("checking the city's regional demand", checkDemand);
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
	std::vector<SavedRegionCity> newSavedRegionCities;
	std::string newRemovedConnectionsPath;
	std::vector<Bridge::Connection> newRemovedConnections;
	std::vector<std::string> newSyncedHashcodes;
	std::optional<std::string> newAutosavePath;
	int32_t newAutosaveMinutes = 0;
	bool newAutosaveNow = false;
	std::optional<std::pair<std::string, int32_t>> newRefresh;
	std::optional<std::vector<PlayingCity>> newPlaying;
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
		newSavedRegionCities.swap(savedRegionCities);
		newRemovedConnectionsPath.swap(removedConnectionsPath);
		newRemovedConnections.swap(removedConnections);
		newSyncedHashcodes.swap(syncedHashcodes);
		newAutosavePath.swap(postedAutosavePath);
		newAutosaveMinutes = postedAutosaveMinutes;
		newAutosaveNow = postedAutosaveNow;
		newRefresh.swap(postedRefresh);
		if (postedPlayingChanged)
		{
			newPlaying = postedPlaying;	// copied, since it's kept for the next time the region view opens: the launcher only sends it when it changes
			postedPlayingChanged = false;
		}
	}

	reloadedNeighbors.clear();

	// Whether the game counted last frame's reloaded neighbours again once it handled the connections built or removed with them,
	// which it does between frames (see CheckRegionalDemand). In a guard, like everything below.
	if (!regionalDemandToCheck.empty())
	{
		auto check = [&]() { CheckRegionalDemand(); };
		GuardedCall("checking the open city's regional demand", check);
		regionalDemandCheckPath.clear();
		regionalDemandToCheck.clear();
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
		if (!GuardedCall("building the neighbours' connections", build))
		{
			syncFailed = true;
		}
	}

	// Neighbours whose savegames were replaced, so the open city sees what changed there, eg. a new power plant they could sell
	// power from. New connections and deals reload them too, below.
	if (!newSavedNeighborTiles.empty() && IsOpenCity(newSavedNeighborsPath))
	{
		auto reload = [&]() { ReloadSavedNeighbors(newSavedNeighborTiles); };
		GuardedCall("reloading the cities saved by other mayors", reload);
	}

	// Cities other mayors saved while no city was open, so their tiles in the region view show what changed
	for (const SavedRegionCity& city : newSavedRegionCities)
	{
		RefreshRegionCity(city);
	}

	// The open city's end of connections its neighbours removed (after the neighbours are reloaded, above)
	if (!newRemovedConnections.empty())
	{
		auto remove = [&]() { RemoveNeighborConnections(newRemovedConnections); };
		if (!IsOpenCity(newRemovedConnectionsPath) || !GuardedCall("removing the connections the neighbours removed", remove))
		{
			syncFailed = true;
		}
	}

	// After the connections, since a deal needs one
	for (const PendingDeals& pending : newNeighborDeals)
	{
		auto apply = [&]() { ApplyNeighborDeals(pending); };
		if (!GuardedCall("adding or cancelling the neighbours' deals", apply))
		{
			syncFailed = true;
		}
	}

	// After every reload above, so the open city's demand follows the neighbours as they are now
	bool reloaded = false;
	for (const std::pair<const std::pair<int32_t, int32_t>, bool>& neighbor : reloadedNeighbors)
	{
		if (neighbor.second)
		{
			reloaded = true;
		}
	}
	if (reloaded)
	{
		bool connectionsChanged = !newNeighborConnectionTiles.empty() || !newRemovedConnections.empty();
		auto count = [&]() { CountRegionalDemand(connectionsChanged); };
		GuardedCall("counting the reloaded neighbours in the city's demand", count);
	}

	// Tell the launcher the game now has the server's version of this city, but only if everything that came with it was applied
	// (the launcher posted all of it before these, in this frame or an earlier one). If anything failed, we stay quiet, so the
	// launcher keeps treating the game as out of date and the server doesn't throw away changes the game never got.
	for (const std::string& hashcode : newSyncedHashcodes)
	{
		if (syncFailed)
		{
			Log::Line("Not telling the launcher the game has the city's copy " + hashcode + ", since what came with it failed or was skipped");
		}
		else if (syncedHandler)
		{
			syncedHandler(hashcode);
		}
	}
	if (!newSyncedHashcodes.empty())
	{
		syncFailed = false;	// what's posted from now on comes before the next one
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
		// Not saved yet, eg. a dialog of the game's was open all this time, so it's put off and comes with the notice again once it can be saved
		if (autosaveSaveAt)
		{
			Log::Line("Putting off the autosave, since the city couldn't be saved while the notice was up");
			autosaveSaveAt = 0;
			autosaveNow = true;
		}
		HideAutosaveNotice();
	}

	if (newRefresh)
	{
		if (newRefresh->first.empty())
		{
			HideRefreshNotice();
		}
		else
		{
			ShowRefreshNotice(newRefresh->first, newRefresh->second);
		}
	}
	if (pRefreshWin && GetTickCount64() - refreshUpdated >= kRefreshNoticeMaximum)
	{
		HideRefreshNotice();
	}

	// The playing now icons are made again when the launcher's list changes, and follow the region view every frame as it scrolls
	if (newPlaying && pPlayingView)
	{
		MakePlayingIcons(*newPlaying);
	}
	PlacePlayingIcons();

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
		if (!warning->claimPrompt && IsSameSavegame(warning->path, warnedPath))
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

// The game's button clicks, and the mouse on the warning, which doesn't reach the map under it, like the chat panel's.
// The refresh notice comes here too, for the mouse anywhere over the view while it's shown.
bool GuardDialog::DoWinProcMessage(cIGZWin* pSender, cGZMessage& msg)
{
	// The refresh notice keeps every click, and the rest of the mouse, from the view under it
	if (pRefreshWin && pSender == pRefreshWin)
	{
		switch (msg.dwMessageType)
		{
		case kGZWinMessageMouseDownL:
		case kGZWinMessageMouseUpL:
		case kGZWinMessageMouseDownR:
		case kGZWinMessageMouseUpR:
		case kGZWinMessageMouseWheel:
		case kGZWinMessageMouseMove:
			return true;
		}
		return false;
	}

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

	// The pinned SDK gets this function's return type wrong, so we ignore what it returns. The game keeps text as UTF-8.
	pCity->SetMayorName(cRZBaseString(mayor.c_str()));
	renamedPath = path;

	Log::Line("Set the mayor name to " + mayor + " for this takeover");
}

// SC4 builds a city's side of its neighbours' connections when it loads the city. When the launcher replaced a neighbour's
// savegame while the city is open, we read the neighbour again from it, then send the game the message Reconcile Edges sends
// when it's done (see kSC4MessageRegionalCityChanged). That builds the connections the same way as when the city loads.
// We only send that final message, so the game builds the connections but doesn't change the terrain along the edge, the
// way Reconcile Edges would beforehand.
void GuardDialog::BuildNeighborConnections(const std::string& path, const std::vector<std::pair<int32_t, int32_t>>& tiles, const std::string& title, const std::string& text, const std::vector<Bridge::NeighborAdvice>& advices)
{
	if (!IsOpenCity(path))
	{
		Log::Line("Ignored new neighbour connections for a city that isn't open anymore: " + path);
		syncFailed = true;
		return;
	}

	cISC4AppPtr pApp;
	cISC4City* pCity = pApp->GetCity();
	cISC4Region* pRegion = pApp->GetRegion();
	if (!pCity->GetEstablished() || !pRegion)
	{
		syncFailed = true;
		return;	// SC4 builds all of them when the city is established
	}

	// Connections the city was loaded with are already built, so only the advisors tell the player. Only if they all are: new ones
	// from another neighbour can come in the same frame, and theirs still need building.
	bool loaded = !advices.empty();
	for (const Bridge::NeighborAdvice& advice : advices)
	{
		if (!advice.loaded)
		{
			loaded = false;
		}
	}
	if (!loaded)
	{
		for (const std::pair<int32_t, int32_t>& tile : tiles)
		{
			if (!ReloadNeighbor(tile.first, tile.second))
			{
				syncFailed = true;	// its connections can't be built without it
			}
		}

		cIGZMessageServer2Ptr pMsgServ;
		if (!pMsgServ)
		{
			syncFailed = true;
			return;
		}

		cRZMessage2Standard message;
		message.SetType(kSC4MessageRegionalCityChanged);
		message.SetData1(0);
		message.SetData2(1);
		message.SetData3(1);
		message.AddRef();	// it's a local variable, so its count must never drop to zero, or the game would try to free it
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
	globals.emplace_back("sc4mp_neighbor_" + advice.advisor + "_mayor", advice.mayor);
	globals.emplace_back("sc4mp_neighbor_" + advice.advisor + "_city", advice.city);
	globals.emplace_back("sc4mp_neighbor_" + advice.advisor + "_networks", advice.networks);

	// The middle of the cell (the game's own subjects are in cells, not meters)
	return PushAdvice(advice.advisor, eventID, globals, true, advice.cellX + 0.5f, advice.cellZ + 0.5f);
}

// Pushes the advice script's event `eventID` (ui/NeighborAdvice.lua) after setting the Lua `globals` its text uses, with the location its
// go-to link jumps to, if it has one. A neighbour saving again and again shouldn't bring up an advisor every time, so each kind of advice
// (`key`) waits a while (kAdviceCooldown) before it's shown again.
// Returns false only if the advice couldn't be pushed. It returns true even when it skipped the advice because of that wait, since the
// player was just told about the same kind of change; that's why no fallback alert appears then. `pShown`, if given, is set to whether
// it was really pushed this time, not skipped.
bool GuardDialog::PushAdvice(const std::string& key, uint32_t eventID, const std::vector<std::pair<std::string, std::string>>& globals, bool hasLocation, float x, float z, bool* pShown)
{
	if (pShown)
	{
		*pShown = false;
	}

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
	if (pShown)
	{
		*pShown = pushed;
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
		cISC4NeighborsSimulator* pSimulator = GetNeighborsSimulator(pCity);
		if (pSimulator)
		{
			pSimulator->UpdateCommodityStats(pCity);	// what the city could buy or sell from its neighbours, as the game works out every month
		}
		Log::Line("Reloaded " + std::to_string(tiles.size()) + " cities saved by other mayors");
	}
}

// The game counts the neighbours' population and jobs in the open city's demand when the city opens, and after that only when a
// connection to a neighbour is built or removed. Reloading a neighbour gives it a new record, but the game keeps the old record, with
// the old numbers, as the one it counted, so demand stays as it was. So after neighbours are reloaded, this has the game count them
// again the same way, by handing its demand simulator the message for a new connection (see kSC4MessageNeighborConnectionCreated).
//  -> Nothing is counted twice: the game takes away what it counted last time before it adds what the neighbours have now.
//  -> The DLL doesn't add the difference itself: the game would add it again with the next connection anyone builds or removes,
//     since it would still take away the old record's numbers.
//  -> Only established cities connected to the open one count, the same ones as when the city opens.
// `connectionsChanged` says whether connections were also built or removed this frame. The game counts again for those itself, but
// only later, since it posts its messages, so the next frame logs whether that added anything (see CheckRegionalDemand).
void GuardDialog::CountRegionalDemand(bool connectionsChanged)
{
	cISC4AppPtr pApp;
	cISC4City* pCity = nullptr;
	if (pApp)
	{
		pCity = pApp->GetCity();
	}
	if (!pCity || !pCity->GetEstablished())
	{
		return;
	}
	cISC4DemandSimulator* pDemandSimulator = pCity->GetDemandSimulator();
	cRZAutoRefCount<cIGZMessageTarget2> pTarget;
	if (!pDemandSimulator || !pDemandSimulator->QueryInterface(GZCLSID::kcIGZMessageTarget2, pTarget.AsPPVoid()))
	{
		Log::Line("Unable to find the game's demand simulator, so the city's demand doesn't follow the reloaded neighbours");
		return;
	}

	std::vector<RegionalDemand> before = ReadRegionalDemand(pCity);

	cRZMessage2Standard message;
	message.SetType(kSC4MessageNeighborConnectionCreated);
	message.AddRef();	// it's a local variable, so its count must never drop to zero, or the game would try to free it
	pTarget->DoMessage(static_cast<cIGZMessage2Standard*>(&message));	// the game reads it as a cIGZMessage2Standard

	std::vector<RegionalDemand> after = ReadRegionalDemand(pCity);
	int32_t cities = SumConnectedNeighbors(pCity, after);
	int32_t changed = 0;
	for (size_t i = 0; i < after.size() && i < before.size(); i++)
	{
		if (before[i].kind != after[i].kind || IsSameNumber(before[i].value, after[i].value))
		{
			continue;
		}
		changed++;
		Log::Line("Regional demand " + RegionalDemandText(after[i]) + ": " + WholeNumber(before[i].value) + " -> " + WholeNumber(after[i].value) + ", and the connected neighbours have " + WholeNumber(after[i].counted) + " (" + WholeNumber(after[i].saved) + " in their savegames)");
	}
	Log::Line("Counted the reloaded neighbours in the city's demand, as when it opens: " + std::to_string(changed) + " of " + std::to_string(after.size()) + " kinds changed, with " + std::to_string(cities) + " connected neighbours");

	if (connectionsChanged)
	{
		cRZBaseString path;
		pCity->GetCitySaveFilePath(path);
		regionalDemandCheckPath = Text::ToUtf8(path.ToChar());
		for (const RegionalDemand& demand : after)
		{
			regionalDemandToCheck[demand.kind] = demand.value;
		}
	}
}

// After neighbours were reloaded and connections to them were built or removed in the same frame, the game counts the neighbours
// again once it handles the messages it posted for those connections, which is after that frame. It should add nothing more, since
// CountRegionalDemand already had it count them as they are now. This logs what changed since then, so SC4MP.log shows whether the
// game counted anything twice. (A new month starting just then can also move it a little, with the game's monthly guess of how much
// the neighbours grew.)
void GuardDialog::CheckRegionalDemand()
{
	if (!IsOpenCity(regionalDemandCheckPath))
	{
		return;	// the player left the city
	}

	cISC4AppPtr pApp;
	cISC4City* pCity = pApp->GetCity();
	int32_t changed = 0;
	for (const RegionalDemand& demand : ReadRegionalDemand(pCity))
	{
		std::map<uint32_t, float>::const_iterator counted = regionalDemandToCheck.find(demand.kind);
		if (counted == regionalDemandToCheck.end() || IsSameNumber(counted->second, demand.value))
		{
			continue;
		}
		changed++;
		Log::Line("Regional demand " + RegionalDemandText(demand) + " changed again once the game handled the new connections: " + WholeNumber(counted->second) + " -> " + WholeNumber(demand.value));
	}
	if (changed == 0)
	{
		Log::Line("The city's demand didn't change again once the game handled the new connections, so nothing was counted twice");
	}
}

// Reads the city at tile `x`, `z` again from its savegame, which the launcher replaced. Returns false, after logging why, if the region has
// no city there (eg. it was founded after the region was loaded), or if the game couldn't read the savegame back. `what` is what the log
// calls the city (eg. "neighbour").
static bool ReloadRegionalCity(cISC4Region* pRegion, int32_t x, int32_t z, const std::string& what)
{
	// The pinned gzcom-dll says GetCity returns a cISC4RegionalCity*, but the game really returns the region's own reference to the
	// city, and its ReloadCity takes that same kind of reference. Here the pointer the region gave is only handed straight back to the
	// region, so its real type doesn't matter. This was checked in game.
	cISC4RegionalCity* pCity = pRegion->GetCity(static_cast<uint32_t>(x), static_cast<uint32_t>(z));
	if (!pCity)
	{
		Log::Line("Unable to find the " + what + " at " + std::to_string(x) + ", " + std::to_string(z));
		return false;
	}
	pRegion->ReloadCity(pCity);	// returns nothing in the game, whatever the pinned header says

	// The game takes the city out of the region before reading its savegame again, and leaves it out if it can't read it
	if (!pRegion->GetCity(static_cast<uint32_t>(x), static_cast<uint32_t>(z)))
	{
		Log::Line("The " + what + " at " + std::to_string(x) + ", " + std::to_string(z) + " couldn't be read back after reloading it, so it's missing from the region");
		return false;
	}
	return true;
}

// The region's folder name (eg. "Hills"), which the launcher names a region by, as the server does. The game's name for the region is
// different, since the launcher puts "[SC4MP] " in front of it. GetDirectoryName really returns the game's own string, which starts like
// a cIGZString, as the pinned gzcom-dll's SC4String says. Only the part after the last slash is kept, in case it's ever a longer path.
static std::string GetRegionFolderName(cISC4Region* pRegion)
{
	SC4String* pDirectory = pRegion->GetDirectoryName();
	if (!pDirectory)
	{
		return std::string();
	}

	std::string folder = Text::ToUtf8(pDirectory->AsIGZString()->ToChar());
	size_t slash = folder.find_last_of("\\/");
	if (slash != std::string::npos)
	{
		folder = folder.substr(slash + 1);
	}
	return folder;
}

// A picture's size for the log, eg. "256 by 187"
static std::string PictureSize(cIGZBuffer* pPicture)
{
	return std::to_string(pPicture->Width()) + " by " + std::to_string(pPicture->Height());
}

static bool IsSameSize(cIGZBuffer* pFirst, cIGZBuffer* pSecond)
{
	return pFirst->Width() == pSecond->Width() && pFirst->Height() == pSecond->Height();
}

static void ReleasePicture(cIGZBuffer*& pPicture)
{
	if (pPicture)
	{
		pPicture->Release();
		pPicture = nullptr;
	}
}

// Draws the picture of the city at tile `x`, `z` in the region view again from its savegame, once the city has been reloaded. It does
// what the game's Delete City button does to a deleted city's tile, but with the savegame's pictures instead of the default ones, the
// way the region screen puts them on the tile when it's made. Returns what it did, for the log.
//
// Nothing is changed until everything it needs is found and checked, so a region screen SC4MP doesn't know is left as it was.
static std::string RedrawRegionCity(cIGZWin* pScreen, cISC4Region* pRegion, int32_t x, int32_t z)
{
	if (!IsKnownRegionScreen(pScreen))
	{
		char found[16]{};
		std::snprintf(found, sizeof(found), "%08X", static_cast<uint32_t>(*reinterpret_cast<const uintptr_t*>(pScreen)));
		return std::string("left its picture as it was, since the region screen isn't the one SC4MP knows (") + found + "), eg. another version of the game";
	}
	uint8_t* pScreenBytes = reinterpret_cast<uint8_t*>(pScreen);
	void* pView = *reinterpret_cast<void**>(pScreenBytes + kRegionScreenViewOffset);
	if (!pView || *reinterpret_cast<const uintptr_t*>(pView) != kRegionViewFunctionTable)
	{
		return "left its picture as it was, since the region screen's view isn't the one SC4MP knows";
	}

	uint8_t* pCities = nullptr;
	size_t cityCount = 0;
	if (!GetRegionCities(pScreen, pCities, cityCount))
	{
		return "left its picture as it was, since the region screen's list of cities isn't the one SC4MP knows";
	}
	uint8_t* pRecord = nullptr;
	for (size_t i = 0; i < cityCount; i++)
	{
		uint8_t* pCandidate = pCities + i * kRegionCitySize;
		if (*reinterpret_cast<const int32_t*>(pCandidate + kRegionCityXOffset) == x && *reinterpret_cast<const int32_t*>(pCandidate + kRegionCityZOffset) == z)
		{
			pRecord = pCandidate;
			break;
		}
	}
	if (!pRecord)
	{
		return "left its picture as it was, since the region screen has no record of a city there";
	}

	// Every city's record has a picture (the default one, if nothing else), so a record without one isn't the kind SC4MP knows
	cIGZBuffer** ppPictures = reinterpret_cast<cIGZBuffer**>(pRecord + kRegionCityPictureOffset);	// the picture, its mask, the transportation view's picture and its mask
	if (pRecord[kRegionCitySizeOffset] > 2 || !ppPictures[0])
	{
		return "left its picture as it was, since its record in the region screen isn't the kind SC4MP knows";
	}

	// The savegame's path, from the reloaded city, as the region screen gets it. GetCity really returns the region's own reference to the
	// city (see ReloadRegionalCity), which holds the pointer to the city first. What GetCitySaveFilePath returns isn't used, since the game
	// itself only checks whether the path is empty.
	cISC4RegionalCity* pReference = pRegion->GetCity(static_cast<uint32_t>(x), static_cast<uint32_t>(z));
	cISC4RegionalCity* pCity = nullptr;
	if (pReference)
	{
		pCity = *reinterpret_cast<cISC4RegionalCity**>(pReference);
	}
	cRZBaseString path;
	if (pCity)
	{
		pCity->GetCitySaveFilePath(path);
	}
	if (path.Strlen() == 0)
	{
		return "left its picture as it was, since its savegame's path is unknown";
	}

	// The same checks as the region screen makes when it's made, which puts the default pictures on the tile instead. The server doesn't
	// check the pictures in pushed savegames, and some had the wrong ones (sc4multiplayer/sc4mp-server#297).
	//  -> the picture and its mask must be the same size, since the mask is put into the picture
	//  -> the transportation view's picture is only kept with its mask, both the size of the picture
	//  -> SC4MP also puts the default pictures on the tile if there's no mask, or the picture is far bigger than any city's, since the
	//     game would make what the view draws from them, and the savegame is broken then
	cIGZBuffer* pPicture = nullptr;
	cIGZBuffer* pMask = nullptr;
	cIGZBuffer* pTransportationPicture = nullptr;
	cIGZBuffer* pTransportationMask = nullptr;
	bool loaded = reinterpret_cast<LoadCityPicturesFunction>(kLoadCityPictures)(&path, &pPicture, &pMask, &pTransportationPicture, &pTransportationMask) != 0;
	std::string wrong;	// why the default pictures go on the tile, if they do
	if (!loaded || !pPicture || !pMask)
	{
		wrong = "its savegame has no picture";
	}
	else if (!IsSameSize(pPicture, pMask))
	{
		wrong = "its savegame's picture is " + PictureSize(pPicture) + " and its mask " + PictureSize(pMask);
	}
	else if (pPicture->Width() < 1 || pPicture->Height() < 1 || pPicture->Width() > kMaxRegionCityPicture || pPicture->Height() > kMaxRegionCityPicture)
	{
		wrong = "its savegame's picture is " + PictureSize(pPicture);
	}
	if (!wrong.empty() || !pTransportationPicture || !pTransportationMask || !IsSameSize(pTransportationPicture, pTransportationMask) || !IsSameSize(pPicture, pTransportationPicture))
	{
		ReleasePicture(pTransportationPicture);
		ReleasePicture(pTransportationMask);
	}

	std::string done;
	if (wrong.empty())
	{
		// In place of the record's own pictures, with the references LoadCityPictures gave, as the region screen does when it's made
		done = "drew its picture again from its savegame (" + PictureSize(pPicture) + ")";
		cIGZBuffer* pictures[] = { pPicture, pMask, pTransportationPicture, pTransportationMask };
		for (size_t i = 0; i < 4; i++)
		{
			ReleasePicture(ppPictures[i]);
			ppPictures[i] = pictures[i];
		}
	}
	else
	{
		done = "drew the default picture in its place, since " + wrong;
		ReleasePicture(pPicture);
		ReleasePicture(pMask);
		reinterpret_cast<SetDefaultPicturesFunction>(kSetDefaultPictures)(pScreen, pRecord);
	}
	reinterpret_cast<RebuildCityPicturesFunction>(kRebuildCityPictures)(pScreen, pRecord);
	reinterpret_cast<UpdateViewCityFunction>(kUpdateViewCity)(pView, pRecord);
	reinterpret_cast<UpdateRegionPopulationFunction>(kUpdateRegionPopulation)(pScreen);
	return done;
}

// Reads a city another mayor saved again from its savegame, which the launcher replaced while no city was open, so its tile in the region
// view shows its new name and population (and what shows when the mouse is over it), then draws its picture again. Only while the game
// shows that region's view, so never while a city is open or opening: the player's click on a city and this both run on the game thread.
// Logs one line saying what it did.
void GuardDialog::RefreshRegionCity(const SavedRegionCity& city)
{
	std::string where = "the region view's city at " + std::to_string(city.x) + ", " + std::to_string(city.z) + " in " + city.region;

	cISC4AppPtr pApp;
	cISC4Region* pRegion = nullptr;
	if (pApp)
	{
		pRegion = pApp->GetRegion();
	}
	if (!pRegion)
	{
		Log::Line("Not reloading " + where + ", since no region is loaded");
		return;
	}
	if (pApp->GetCity())
	{
		Log::Line("Not reloading " + where + ", since a city is open");
		return;
	}

	cIGZWin* pScreen = nullptr;
	if (getRegionScreen)
	{
		pScreen = getRegionScreen();
	}
	if (!pScreen || !pScreen->IsVisible())
	{
		Log::Line("Not reloading " + where + ", since the region view isn't shown");
		return;
	}

	// The launcher is putting every city in the regions again, and the player opens the region again once it's done
	if (pRefreshWin)
	{
		Log::Line("Not reloading " + where + ", since the launcher is refreshing the regions");
		return;
	}

	// Tried again on a later frame, once the player has answered the game's dialog (eg. the one to delete a city)
	if (IsGameModal())
	{
		PostRegionCitySaved(city.region, city.x, city.z);
		return;
	}

	// In a guard, since GetDirectoryName's string is read by its layout (see GetRegionFolderName)
	std::string shown;
	auto readFolder = [&]() { shown = GetRegionFolderName(pRegion); };
	if (!CrashGuard::Call("reading the region's folder name", readFolder) || shown != city.region)
	{
		Log::Line("Not reloading " + where + ", since the region shown is " + shown);
		return;
	}

	// A city that can't be read back is left out of the region, as the game leaves it, and its picture is left as it was
	bool reloaded = false;
	auto reload = [&]() { reloaded = ReloadRegionalCity(pRegion, city.x, city.z, "region view's city"); };
	if (!GuardedCall("reloading a city in the region view", reload) || !reloaded)
	{
		return;	// the guard or ReloadRegionalCity logged why
	}

	std::string picture;
	auto redraw = [&]() { picture = RedrawRegionCity(pScreen, pRegion, city.x, city.z); };
	if (!GuardedCall("drawing a city's picture again in the region view", redraw))
	{
		picture = "drawing its picture again went wrong, so the tile may look wrong until the region view opens again";
	}
	Log::Line("Reloaded " + where + ", and " + picture);
}

// Removes the open city's end of connections its neighbours removed
void GuardDialog::RemoveNeighborConnections(const std::vector<Bridge::Connection>& connections)
{
	cISC4AppPtr pApp;
	cISC4City* pCity = pApp->GetCity();
	cISC4NeighborsSimulator* pSimulator = nullptr;
	if (pCity && pCity->GetEstablished())
	{
		pSimulator = GetNeighborsSimulator(pCity);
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
	else
	{
		syncFailed = true;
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
		syncFailed = true;
		return;
	}

	cISC4AppPtr pApp;
	cISC4City* pCity = pApp->GetCity();
	if (!pCity->GetEstablished())
	{
		syncFailed = true;
		return;
	}

	const Bridge::NeighborDeals& deals = pending.deals;

	// The deals this adds, which the advice's Decline link may cancel. Ones the city was loaded with came with it, so they're the
	// neighbour's new deals as they are.
	std::vector<int32_t> addedTypes;
	if (deals.loaded)
	{
		addedTypes = deals.added;
	}

	if (!deals.loaded)
	{
		cISC4NeighborsSimulator* pSimulator = GetNeighborsSimulator(pCity);
		if (!pSimulator || !ReloadNeighbor(pending.x, pending.z))
		{
			syncFailed = true;
			return;
		}

		// The deals the open city has with that neighbour, by type. Not those that were cancelled or ran out, which a new deal of the
		// same type replaces.
		std::vector<int32_t> existing;
		int32_t cancelled = 0;
		{
			SC4List<cISC4NeighborDeal*> cityDeals;
			pSimulator->FindDealsAll(cityDeals);
			cityDeals.ForEach([&](cISC4NeighborDeal*& pDeal)
			{
				if (!pDeal || pDeal->CheckFlagsOr(kDealEndedFlags))
				{
					return;
				}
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
			if (neighborX != pending.x || neighborZ != pending.z)
			{
				return;
			}
			pNeighbor->UpdateLocalDeals();	// as the game does before reading them when the city loads

			// The pinned gzcom-dll says GetLocalDeals takes a std::list, but the game really fills in its own kind of list, which
			// SC4List matches. Either way the game only gets the list's address, so we can hand it our SC4List.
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
					addedTypes.push_back(type);
					added++;
				}
				pDeal->Release();
			});
		});

		pSimulator->MarkDealsDirty();
		Log::Line("Added " + std::to_string(added) + " and cancelled " + std::to_string(cancelled) + " deals with the neighbour at " + std::to_string(pending.x) + ", " + std::to_string(pending.z));
	}

	CancelDuplicateDeals();

	bool advised = true;
	if (!deals.added.empty())
	{
		RegisterAdviceCommands();

		std::vector<std::pair<std::string, std::string>> globals;
		globals.emplace_back("sc4mp_neighbor_deals_added_mayor", deals.mayor);
		globals.emplace_back("sc4mp_neighbor_deals_added_city", deals.city);
		globals.emplace_back("sc4mp_neighbor_deals_added", deals.addedText);
		bool shown = false;
		advised = PushAdvice("deals added", kNeighborDealAddedEvent, globals, false, 0, 0, &shown) && advised;

		// The deals the advice's Decline link cancels, only once it's really shown: skipped (eg. another neighbour's was just shown),
		// the advice on screen is still about the deals before, and its Decline must not cancel these
		if (shown)
		{
			declinableDealsX = pending.x;
			declinableDealsSize = deals.neighborSize;
			declinableDealsZ = pending.z;
			declinableDeals = addedTypes;	// not the ones the city already had (eg. its mayor made the same deal), which Decline must not cancel
		}
	}
	if (!deals.removed.empty())
	{
		std::vector<std::pair<std::string, std::string>> globals;
		globals.emplace_back("sc4mp_neighbor_deals_removed_mayor", deals.mayor);
		globals.emplace_back("sc4mp_neighbor_deals_removed_city", deals.city);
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
	cISC4NeighborsSimulator* pSimulator = GetNeighborsSimulator(pCity);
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
	if (status == SCLuaUtil::RegisterLuaFunctionStatus::Ok)
	{
		registeredAdvisorSystem = pAdvisorSystem;
	}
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
	cISC4NeighborsSimulator* pSimulator = GetNeighborsSimulator(pCity);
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
			if (!pDeal)
			{
				return;
			}
			int32_t otherX = 0;
			int32_t otherZ = 0;
			pDeal->GetRegionCellOnOtherSideOfConnection(otherX, otherZ);
			if (pDeal->CheckFlagsOr(kDealEndedFlags))
			{
				return;	// already over
			}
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
	cISC4Simulator* pSimulator = pCity->GetSimulator();
	if (!pSimulator)
	{
		return;
	}
	cIGZDate* pNow = pSimulator->GetSimDate();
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
// city there (eg. it was founded after the region was loaded). Once per frame: its new connections, its deals and its savegame may all
// come in the same frame, and each would reload it again, so the others get the first one's result.
bool GuardDialog::ReloadNeighbor(int32_t x, int32_t z)
{
	std::map<std::pair<int32_t, int32_t>, bool>::iterator reloaded = reloadedNeighbors.find(std::make_pair(x, z));
	if (reloaded != reloadedNeighbors.end())
	{
		return reloaded->second;
	}
	reloadedNeighbors[std::make_pair(x, z)] = false;	// until it's reloaded, also if reloading it faults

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
		pSimulator = GetNeighborsSimulator(pCity);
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

	if (!ReloadRegionalCity(pRegion, x, z, "neighbour"))
	{
		return false;
	}
	Log::Line("Reloaded the neighbour at " + std::to_string(x) + ", " + std::to_string(z));
	reloadedNeighbors[std::make_pair(x, z)] = true;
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
