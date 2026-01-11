#pragma once

#include <shellapi.h>

class NewProcessInjector {
public:
	NewProcessInjector(HANDLE hSessionManagerProcess);
	~NewProcessInjector();

	// Disable copying and moving to keep using the same
	// counter variable.
	NewProcessInjector(const NewProcessInjector&) = delete;
	NewProcessInjector(NewProcessInjector&&) noexcept = delete;
	NewProcessInjector& operator=(const NewProcessInjector&) = delete;
	NewProcessInjector& operator=(NewProcessInjector&&) noexcept = delete;

	static void HandleCreatedProcess(LPPROCESS_INFORMATION lpProcessInformation); // made public for external hooks

	// Typedefs for internal CreateProcess functions (used for hooking)
	using CreateProcessInternalW_t = BOOL(WINAPI*)(
		HANDLE hToken,
		LPCWSTR lpApplicationName,
		LPWSTR lpCommandLine,
		LPSECURITY_ATTRIBUTES lpProcessAttributes,
		LPSECURITY_ATTRIBUTES lpThreadAttributes,
		BOOL bInheritHandles,
		DWORD dwCreationFlags,
		LPVOID lpEnvironment,
		LPCWSTR lpCurrentDirectory,
		LPSTARTUPINFOW lpStartupInfo,
		LPPROCESS_INFORMATION lpProcessInformation,
		DWORD_PTR unknown);

	using CreateProcessInternalA_t = BOOL(WINAPI*)(
		HANDLE hToken,
		LPCSTR lpApplicationName,
		LPSTR lpCommandLine,
		LPSECURITY_ATTRIBUTES lpProcessAttributes,
		LPSECURITY_ATTRIBUTES lpThreadAttributes,
		BOOL bInheritHandles,
		DWORD dwCreationFlags,
		LPVOID lpEnvironment,
		LPCSTR lpCurrentDirectory,
		LPSTARTUPINFOA lpStartupInfo,
		LPPROCESS_INFORMATION lpProcessInformation,
		DWORD_PTR unknown);

	// Expose CreateProcessInternal hook functions so customization_session can register hooks.
	static BOOL WINAPI CreateProcessInternalW_Hook(
		HANDLE hToken,
		LPCWSTR lpApplicationName,
		LPWSTR lpCommandLine,
		LPSECURITY_ATTRIBUTES lpProcessAttributes,
		LPSECURITY_ATTRIBUTES lpThreadAttributes,
		BOOL bInheritHandles,
		DWORD dwCreationFlags,
		LPVOID lpEnvironment,
		LPCWSTR lpCurrentDirectory,
		LPSTARTUPINFOW lpStartupInfo,
		LPPROCESS_INFORMATION lpProcessInformation,
		DWORD_PTR unknown);

	static BOOL WINAPI CreateProcessInternalA_Hook(
		HANDLE hToken,
		LPCSTR lpApplicationName,
		LPSTR lpCommandLine,
		LPSECURITY_ATTRIBUTES lpProcessAttributes,
		LPSECURITY_ATTRIBUTES lpThreadAttributes,
		BOOL bInheritHandles,
		DWORD dwCreationFlags,
		LPVOID lpEnvironment,
		LPCSTR lpCurrentDirectory,
		LPSTARTUPINFOA lpStartupInfo,
		LPPROCESS_INFORMATION lpProcessInformation,
		DWORD_PTR unknown);

	// Static storage for original function pointers (trampolines)
	static CreateProcessInternalW_t s_originalCreateProcessInternalW;
	static CreateProcessInternalA_t s_originalCreateProcessInternalA;

private:
	using CreateProcessW_t = BOOL(WINAPI*)(
		LPCWSTR lpApplicationName,
		LPWSTR lpCommandLine,
		LPSECURITY_ATTRIBUTES lpProcessAttributes,
		LPSECURITY_ATTRIBUTES lpThreadAttributes,
		BOOL bInheritHandles,
		DWORD dwCreationFlags,
		LPVOID lpEnvironment,
		LPCWSTR lpCurrentDirectory,
		LPSTARTUPINFOW lpStartupInfo,
		LPPROCESS_INFORMATION lpProcessInformation);

	using CreateProcessA_t = BOOL(WINAPI*)(
		LPCSTR lpApplicationName,
		LPSTR lpCommandLine,
		LPSECURITY_ATTRIBUTES lpProcessAttributes,
		LPSECURITY_ATTRIBUTES lpThreadAttributes,
		BOOL bInheritHandles,
		DWORD dwCreationFlags,
		LPVOID lpEnvironment,
		LPCSTR lpCurrentDirectory,
		LPSTARTUPINFOA lpStartupInfo,
		LPPROCESS_INFORMATION lpProcessInformation);

	static BOOL WINAPI CreateProcessW_Hook(
		LPCWSTR lpApplicationName,
		LPWSTR lpCommandLine,
		LPSECURITY_ATTRIBUTES lpProcessAttributes,
		LPSECURITY_ATTRIBUTES lpThreadAttributes,
		BOOL bInheritHandles,
		DWORD dwCreationFlags,
		LPVOID lpEnvironment,
		LPCWSTR lpCurrentDirectory,
		LPSTARTUPINFOW lpStartupInfo,
		LPPROCESS_INFORMATION lpProcessInformation);

	static BOOL WINAPI CreateProcessA_Hook(
		LPCSTR lpApplicationName,
		LPSTR lpCommandLine,
		LPSECURITY_ATTRIBUTES lpProcessAttributes,
		LPSECURITY_ATTRIBUTES lpThreadAttributes,
		BOOL bInheritHandles,
		DWORD dwCreationFlags,
		LPVOID lpEnvironment,
		LPCSTR lpCurrentDirectory,
		LPSTARTUPINFOA lpStartupInfo,
		LPPROCESS_INFORMATION lpProcessInformation);

	static BOOL WINAPI ShellExecuteExW_Hook(LPSHELLEXECUTEINFOW pExecInfo);
	static BOOL WINAPI ShellExecuteExA_Hook(LPSHELLEXECUTEINFOA pExecInfo);

	static HANDLE CreateProcessInitAPCMutex(HANDLE sessionManagerProcess, DWORD processId, BOOL initialOwner);

	static NewProcessInjector* volatile pThis; // limited to a single instance at a time

	HANDLE hSessionManagerProcess;
	CreateProcessW_t originalCreateProcessW = nullptr;
	CreateProcessA_t originalCreateProcessA = nullptr;
	volatile long nHookProcCallCounter = 0;
};
