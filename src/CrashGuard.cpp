#include "CrashGuard.h"

#include <ctime>
#include <Windows.h>
#include <DbgHelp.h>

static LPTOP_LEVEL_EXCEPTION_FILTER sPreviousFilter = nullptr;

static LONG WINAPI WriteCrashDump(EXCEPTION_POINTERS* pExceptionPointers)
{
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

	if (sPreviousFilter)
	{
		return sPreviousFilter(pExceptionPointers);
	}
	return EXCEPTION_CONTINUE_SEARCH;
}

void CrashGuard::Install()
{
	// Again after the game (or another plugin) may have put in its own, which then runs after this one
	LPTOP_LEVEL_EXCEPTION_FILTER previous = SetUnhandledExceptionFilter(WriteCrashDump);
	if (previous != WriteCrashDump)
	{
		sPreviousFilter = previous;
	}
}

bool CrashGuard::CallRaw(void (*function)(void*), void* context, uint32_t& code)
{
	__try
	{
		function(context);
		return true;
	}
	__except (EXCEPTION_EXECUTE_HANDLER)
	{
		code = GetExceptionCode();
		return false;
	}
}
