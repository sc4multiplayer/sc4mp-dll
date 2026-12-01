#include "CrashGuard.h"

#include <ctime>
#include <Windows.h>
#include <DbgHelp.h>

static LPTOP_LEVEL_EXCEPTION_FILTER sPreviousFilter = nullptr;
static LONG sInFilter = 0;	// the filter is running, so a filter that calls back into it (eg. one put in after it) doesn't loop forever

static LONG WINAPI WriteCrashDump(EXCEPTION_POINTERS* pExceptionPointers)
{
	if (InterlockedExchange(&sInFilter, 1))
	{
		return EXCEPTION_CONTINUE_SEARCH;
	}

	std::time_t now = std::time(nullptr);
	std::tm local{};
	localtime_s(&local, &now);
	wchar_t name[64]{};
	std::wcsftime(name, 64, L"SC4MP-crash-%Y%m%d-%H%M%S.dmp", &local);

	std::wstring path = Log::Directory() + name;
	HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
	if (file != INVALID_HANDLE_VALUE)
	{
		MINIDUMP_EXCEPTION_INFORMATION exceptionInformation{};
		exceptionInformation.ThreadId = GetCurrentThreadId();
		exceptionInformation.ExceptionPointers = pExceptionPointers;
		exceptionInformation.ClientPointers = FALSE;
		// Loaded only now, since the DLL may only import what Windows 7 has in its allowlist
		using MiniDumpWriteDumpFunction = BOOL(WINAPI*)(HANDLE, DWORD, HANDLE, MINIDUMP_TYPE, PMINIDUMP_EXCEPTION_INFORMATION, PMINIDUMP_USER_STREAM_INFORMATION, PMINIDUMP_CALLBACK_INFORMATION);
		HMODULE dbghelp = LoadLibraryW(L"dbghelp.dll");
		if (dbghelp)
		{
			MiniDumpWriteDumpFunction writeDump = reinterpret_cast<MiniDumpWriteDumpFunction>(GetProcAddress(dbghelp, "MiniDumpWriteDump"));
			if (writeDump)
			{
				writeDump(GetCurrentProcess(), GetCurrentProcessId(), file, MiniDumpWithIndirectlyReferencedMemory, &exceptionInformation, nullptr, nullptr);
			}
		}
		CloseHandle(file);
	}

	char codeText[16]{};
	std::snprintf(codeText, sizeof(codeText), "0x%08X", static_cast<uint32_t>(pExceptionPointers->ExceptionRecord->ExceptionCode));
	char addressText[32]{};
	std::snprintf(addressText, sizeof(addressText), "%p", pExceptionPointers->ExceptionRecord->ExceptionAddress);
	Log::Line(std::string("The game crashed (") + codeText + " at " + addressText + "), so a crash dump was written next to this log");

	LONG result = EXCEPTION_CONTINUE_SEARCH;
	if (sPreviousFilter)
	{
		result = sPreviousFilter(pExceptionPointers);
	}
	InterlockedExchange(&sInFilter, 0);
	return result;
}

void CrashGuard::Install()
{
	// Once: put in again, it would keep a filter put in after it (which calls this one) as the one to call next, and loop forever
	static bool installed = false;
	if (installed)
	{
		return;
	}
	installed = true;

	sPreviousFilter = SetUnhandledExceptionFilter(WriteCrashDump);
}

// Decides which faults CallRaw catches. Only the faults a mistake in the game's code (or in how we call it) causes are caught: a
// bad pointer, a divide by zero, a bad instruction, or memory that couldn't be read. Skipping that one job is safe enough then.
// Everything else is passed on, as if there were no guard:
// - A stack overflow leaves the thread without the spare stack Windows uses to report the next one, so carrying on could end in
//   a crash that leaves no trace at all.
// - C++ exceptions and others belong to whoever threw them, and may be handled further up.
// Passed on, a fault that nobody handles reaches the crash dump writer (see Install), so it can still be found and fixed.
static int GuardFilter(DWORD code)
{
	switch (code)
	{
	case EXCEPTION_ACCESS_VIOLATION:
	case EXCEPTION_INT_DIVIDE_BY_ZERO:
	case EXCEPTION_ILLEGAL_INSTRUCTION:
	case EXCEPTION_IN_PAGE_ERROR:
	case EXCEPTION_ARRAY_BOUNDS_EXCEEDED:
	case EXCEPTION_DATATYPE_MISALIGNMENT:
		return EXCEPTION_EXECUTE_HANDLER;
	}
	return EXCEPTION_CONTINUE_SEARCH;
}

bool CrashGuard::CallRaw(void (*function)(void*), void* context, uint32_t& code)
{
	__try
	{
		function(context);
		return true;
	}
	__except (GuardFilter(GetExceptionCode()))
	{
		code = GetExceptionCode();
		return false;
	}
}
