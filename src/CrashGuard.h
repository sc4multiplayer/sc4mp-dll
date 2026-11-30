#pragma once
#include "Log.h"

#include <cstdint>
#include <cstdio>
#include <string>

// Keeps a fault in SC4MP's own calls into the game (eg. cancelling a deal) from crashing the game, and writes a crash dump next to
// SC4MP.log when the game crashes anyway, so it can be found and fixed.
namespace CrashGuard
{
	// Writes SC4MP-crash-<time>.dmp next to SC4MP.log when the game crashes, then lets the game (or Windows) handle the crash as before.
	// Called again later, since the game or another plugin may put in its own handler after this one.
	void Install();

	// Calls `function(context)`, and returns false with the fault's code in `code` if it faults. No C++ objects are unwound when it
	// does, so `function` must not rely on its destructors (eg. a lock) for anything but memory.
	bool CallRaw(void (*function)(void*), void* context, uint32_t& code);

	// Calls `function`, and if it faults, logs that `what` failed and returns false instead of crashing the game
	template <typename Function>
	bool Call(const char* what, Function& function)
	{
		uint32_t code = 0;
		bool ok = CallRaw([](void* context) { (*static_cast<Function*>(context))(); }, &function, code);
		if (!ok)
		{
			char codeText[16]{};
			std::snprintf(codeText, sizeof(codeText), "0x%08X", code);
			Log::Line(std::string("Caught a fault (") + codeText + ") while " + what + ", so it was skipped");
		}
		return ok;
	}
}
