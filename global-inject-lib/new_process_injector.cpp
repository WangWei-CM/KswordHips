#include "stdafx.h"
#include "new_process_injector.h"
#include "session_private_namespace.h"
#include "dll_inject.h"
#include "functions.h"
#include "logger.h"
#include <string>
#include <vector>
#include <chrono>

// Define typed static originals
NewProcessInjector::CreateProcessInternalW_t NewProcessInjector::s_originalCreateProcessInternalW = nullptr;
NewProcessInjector::CreateProcessInternalA_t NewProcessInjector::s_originalCreateProcessInternalA = nullptr;

// This static pointer is used in the hook procedure.
// As a result, only one instance of the class can be used at any given time.
NewProcessInjector* volatile NewProcessInjector::pThis;

namespace
{
    // Keep the PROCESS_CREATE_INFO definition identical to HipsMain to preserve layout.
#pragma pack(push, 8)
    typedef struct _PROCESS_CREATE_INFO {
        DWORD dwVersion;
        DWORD dwSharedMemId;
        char szParentProcessPath[MAX_PATH];
        char szChildProcessPath[MAX_PATH];
        LPSTARTUPINFOA lpStartupInfo;
        LPPROCESS_INFORMATION lpProcessInformation;
        DWORD dwCreationFlags;
        LPSTR lpCommandLine;
    } PROCESS_CREATE_INFO, *LPPROCESS_CREATE_INFO;
#pragma pack(pop)

    constexpr const char* HIPS_WINDOW_TITLE = "HIPS_Background_Window";
    constexpr const char* SHARED_MEM_BASE_NAME = "Hips_Process_Create_Shared_Mem_";

    void GenerateUniqueSharedMemName(char* szOutName, SIZE_T nOutBufSize)
    {
        if (szOutName == nullptr || nOutBufSize < MAX_PATH) {
            return;
        }

        static unsigned int s_uAutoIncrement = 0;
        DWORD dwProcessId = GetCurrentProcessId();
        DWORD dwTimeStamp = GetTickCount();

        sprintf_s(szOutName, nOutBufSize, "%s_PID_%u_TS_%u_SEQ_%u",
            SHARED_MEM_BASE_NAME,
            static_cast<unsigned int>(dwProcessId),
            static_cast<unsigned int>(dwTimeStamp),
            static_cast<unsigned int>(s_uAutoIncrement++));
    }

    HWND FindHipsBackgroundWindow()
    {
        return FindWindowA(nullptr, HIPS_WINDOW_TITLE);
    }

    // Now returns the mapping handle via out parameter. The caller must CloseHandle(hFileMapOut) after
    // it has ensured the reader has had a chance to open/read the mapping (SendMessageTimeout returns).
    BOOL CreateAndWriteSharedMem(const PROCESS_CREATE_INFO& processInfo, char* szOutSharedMemName, SIZE_T nOutBufSize, HANDLE* phFileMapOut)
    {
        if (!szOutSharedMemName || nOutBufSize < MAX_PATH || !phFileMapOut) return FALSE;

        GenerateUniqueSharedMemName(szOutSharedMemName, nOutBufSize);

        HANDLE hFileMap = CreateFileMappingA(
            INVALID_HANDLE_VALUE,
            nullptr,
            PAGE_READWRITE,
            0,
            sizeof(PROCESS_CREATE_INFO),
            szOutSharedMemName
        );

        if (hFileMap == nullptr) {
            DWORD err = GetLastError();
            LOG(L"CreateFileMappingA failed for '%S': %u", szOutSharedMemName, err);
            return FALSE;
        }

        // If mapping already exists that's unusual for our generated unique name, log it but continue.
        DWORD createErr = GetLastError();
        if (createErr == ERROR_ALREADY_EXISTS) {
            VERBOSE(L"Warning: shared mem already exists: %S", szOutSharedMemName);
        }

        LPVOID lpMapView = MapViewOfFile(
            hFileMap,
            FILE_MAP_WRITE,
            0,
            0,
            sizeof(PROCESS_CREATE_INFO)
        );

        if (lpMapView == nullptr) {
            DWORD err = GetLastError();
            LOG(L"MapViewOfFile failed for '%S': %u", szOutSharedMemName, err);
            CloseHandle(hFileMap);
            return FALSE;
        }

        // Copy and verify
        __try {
            memcpy(lpMapView, &processInfo, sizeof(PROCESS_CREATE_INFO));
        }
        __except (EXCEPTION_EXECUTE_HANDLER) {
            DWORD exCode = GetExceptionCode();
            LOG(L"Exception writing to shared mem '%S': 0x%08X", szOutSharedMemName, exCode);
            UnmapViewOfFile(lpMapView);
            CloseHandle(hFileMap);
            return FALSE;
        }
        BOOL bFlushSuccess = FlushViewOfFile(lpMapView, sizeof(PROCESS_CREATE_INFO));
        if (!bFlushSuccess) {
            DWORD dwFlushErr = GetLastError();
            VERBOSE(L"FlushViewOfFile failed for shared mem '%S': GetLastError=%u", szOutSharedMemName, dwFlushErr);
            // 刷盘失败不直接返回FALSE（共享内存仍可能可用），但记录严重错误
        }
        else {
            VERBOSE(L"FlushViewOfFile succeeded for shared mem '%S'", szOutSharedMemName);
        }
        // Keep the file mapping handle open so the reader can open it by name. Do not CloseHandle here.
        UnmapViewOfFile(lpMapView);

        *phFileMapOut = hFileMap;

        VERBOSE(L"Wrote PROCESS_CREATE_INFO to shared mem '%S' (size=%u) and left mapping handle open", szOutSharedMemName, (UINT)sizeof(PROCESS_CREATE_INFO));
        return TRUE;
    }

    BOOL SendSharedMemNameToHips(HWND hipsHwnd, const char* szSharedMemName)
    {
        if (hipsHwnd == nullptr || szSharedMemName == nullptr || strlen(szSharedMemName) == 0) {
            LOG(L"SendSharedMemNameToHips: invalid parameters (hwnd=%p, name=%p)", hipsHwnd, szSharedMemName);
            return FALSE;
        }

        COPYDATASTRUCT cds = { 0 };
        cds.dwData = 1;
        cds.cbData = static_cast<DWORD>(strlen(szSharedMemName) + 1);
        cds.lpData = (PVOID)szSharedMemName;

        // Try SendMessageTimeout to avoid potential hangs and to get a return status.
        LRESULT lResult = 0;
        DWORD_PTR dwResult = 0;
        LRESULT sendRet = SendMessageTimeoutA(hipsHwnd, WM_COPYDATA, (WPARAM)GetCurrentProcessId(), (LPARAM)&cds,
            SMTO_ABORTIFHUNG | SMTO_NORMAL, 5000, &dwResult);

        if (sendRet == 0) {
            DWORD err = GetLastError();
            LOG(L"SendMessageTimeoutA(WM_COPYDATA) failed to hwnd=%p for '%S', GetLastError=%u", hipsHwnd, szSharedMemName, err);
            return FALSE;
        }

        // Some receivers return 0 as handled result; log the returned value from the recipient if available
        VERBOSE(L"SendMessageTimeoutA(WM_COPYDATA) returned result=%llu for '%S' to hwnd=%p", (unsigned long long)dwResult, szSharedMemName, hipsHwnd);
        return TRUE;
    }
}

NewProcessInjector::NewProcessInjector(HANDLE hSessionManagerProcess) :
    hSessionManagerProcess(hSessionManagerProcess)
{
    if (_InterlockedCompareExchangePointer(reinterpret_cast<void* volatile*>(&pThis), this, nullptr)) {
        throw std::logic_error("NewProcessInjector - only one instance is supported at any given time");
    }

    // Ensure MinHook is initialized here so hooks take effect even if customization
    // session hasn't initialized MinHook yet.
    MH_STATUS mhStatus = MH_Initialize();
    if (mhStatus != MH_OK && mhStatus != MH_ERROR_ALREADY_INITIALIZED) {
        LOG(L"MH_Initialize failed with status %d", mhStatus);
    }
    else {
        // Prefer the fast undocumented freeze method when possible.
        MH_SetThreadFreezeMethod(MH_FREEZE_METHOD_FAST_UNDOCUMENTED);
    }

    bool anyHookCreated = false;

    // Previously this code created CreateProcessInternal and CreateProcess W/A hooks here.
    // Hooking of CreateProcessInternal is now performed in customization_session.
    VERBOSE(L"Skipping CreateProcessInternal/CreateProcess API hook creation in NewProcessInjector; customization_session will register those hooks");

    // Keep remaining hook setup for advapi/shell etc. (original file continues)...

    // Hook the public CreateProcessW/A APIs as fallback/catch-all are intentionally not created here.

    // Also try CreateProcessWithLogonW/CreateProcessAsUserW/CreateProcessWithTokenW are intentionally not created here.

    // Hook ShellExecuteEx which explorer commonly uses for launching apps
    if (MH_CreateHookApi(L"shell32.dll", "ShellExecuteExW", (LPVOID)ShellExecuteExW_Hook, nullptr) == MH_OK) {
        VERBOSE(L"Created hook for shell32!ShellExecuteExW");
        anyHookCreated = true;
    }
    if (MH_CreateHookApi(L"shell32.dll", "ShellExecuteExA", (LPVOID)ShellExecuteExA_Hook, nullptr) == MH_OK) {
        VERBOSE(L"Created hook for shell32!ShellExecuteExA");
        anyHookCreated = true;
    }

    if (anyHookCreated) {
        // Apply queued hooks immediately so they are active.
        MH_STATUS applyStatus = MH_ApplyQueued();
        if (applyStatus != MH_OK) {
            LOG(L"MH_ApplyQueued failed with status %d", applyStatus);
        }
        else {
            VERBOSE(L"MH_ApplyQueued succeeded");
        }
    }
    else {
        VERBOSE(L"No additional hooks created by NewProcessInjector");
    }
}

NewProcessInjector::~NewProcessInjector()
{
    while (nHookProcCallCounter > 0) {
        Sleep(10);
    }

    _InterlockedCompareExchangePointer(reinterpret_cast<void* volatile*>(&pThis), nullptr, this);
}

BOOL WINAPI NewProcessInjector::CreateProcessInternalW_Hook(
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
    DWORD_PTR unknown)
{
    InterlockedIncrement(&pThis->nHookProcCallCounter);

    BOOL bRet = FALSE;

    __try {
        DWORD dwNewCreationFlags = dwCreationFlags | CREATE_SUSPENDED;

        // Call original via static trampoline
        if (!s_originalCreateProcessInternalW) {
            VERBOSE(L"s_originalCreateProcessInternalW is null - cannot call original");
        }

        bRet = s_originalCreateProcessInternalW(
            hToken,
            lpApplicationName,
            lpCommandLine,
            lpProcessAttributes,
            lpThreadAttributes,
            bInheritHandles,
            dwNewCreationFlags,
            lpEnvironment,
            lpCurrentDirectory,
            lpStartupInfo,
            lpProcessInformation,
            unknown
        );

        DWORD dwError = GetLastError();

        if (bRet) {
            VERBOSE(L"CreateProcessInternalW returned TRUE, pid=%u", lpProcessInformation ? lpProcessInformation->dwProcessId : 0);
            HandleCreatedProcess(lpProcessInformation);

            if (!(dwCreationFlags & CREATE_SUSPENDED)) {
                ResumeThread(lpProcessInformation->hThread);
            }

            VERBOSE(L"New process %u from CreateProcessInternalW( app=%s, cmd=%s )",
                lpProcessInformation->dwProcessId,
                lpApplicationName ? lpApplicationName : L"(NULL)",
                lpCommandLine ? lpCommandLine : L"(NULL)");
        }
        else {
            VERBOSE(L"CreateProcessInternalW returned FALSE, error=%u", dwError);
        }

        SetLastError(dwError);
    }
    __finally {
        InterlockedDecrement(&pThis->nHookProcCallCounter);
    }

    return bRet;
}

// ANSI internal hook
BOOL WINAPI NewProcessInjector::CreateProcessInternalA_Hook(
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
    DWORD_PTR unknown)
{
    InterlockedIncrement(&pThis->nHookProcCallCounter);

    BOOL bRet = FALSE;

    __try {
        DWORD dwNewCreationFlags = dwCreationFlags | CREATE_SUSPENDED;

        if (!s_originalCreateProcessInternalA) {
            VERBOSE(L"s_originalCreateProcessInternalA is null - cannot call original");
        }

        bRet = s_originalCreateProcessInternalA(
            hToken,
            lpApplicationName,
            lpCommandLine,
            lpProcessAttributes,
            lpThreadAttributes,
            bInheritHandles,
            dwNewCreationFlags,
            lpEnvironment,
            lpCurrentDirectory,
            lpStartupInfo,
            lpProcessInformation,
            unknown
        );

        DWORD dwError = GetLastError();

        if (bRet) {
            VERBOSE(L"CreateProcessInternalA returned TRUE, pid=%u", lpProcessInformation ? lpProcessInformation->dwProcessId : 0);
            HandleCreatedProcess(lpProcessInformation);

            if (!(dwCreationFlags & CREATE_SUSPENDED)) {
                ResumeThread(lpProcessInformation->hThread);
            }

            VERBOSE(L"New process %u from CreateProcessInternalA( app=%S, cmd=%S )",
                lpProcessInformation->dwProcessId,
                lpApplicationName ? lpApplicationName : "(NULL)",
                lpCommandLine ? lpCommandLine : "(NULL)");
        }
        else {
            VERBOSE(L"CreateProcessInternalA returned FALSE, error=%u", dwError);
        }

        SetLastError(dwError);
    }
    __finally {
        InterlockedDecrement(&pThis->nHookProcCallCounter);
    }

    return bRet;
}

BOOL WINAPI NewProcessInjector::CreateProcessW_Hook(
    LPCWSTR lpApplicationName,
    LPWSTR lpCommandLine,
    LPSECURITY_ATTRIBUTES lpProcessAttributes,
    LPSECURITY_ATTRIBUTES lpThreadAttributes,
    BOOL bInheritHandles,
    DWORD dwCreationFlags,
    LPVOID lpEnvironment,
    LPCWSTR lpCurrentDirectory,
    LPSTARTUPINFOW lpStartupInfo,
    LPPROCESS_INFORMATION lpProcessInformation)
{
    InterlockedIncrement(&pThis->nHookProcCallCounter);

    BOOL bRet = FALSE;
    __try {
        DWORD dwNewCreationFlags = dwCreationFlags | CREATE_SUSPENDED;

        bRet = pThis->originalCreateProcessW(
            lpApplicationName,
            lpCommandLine,
            lpProcessAttributes,
            lpThreadAttributes,
            bInheritHandles,
            dwNewCreationFlags,
            lpEnvironment,
            lpCurrentDirectory,
            lpStartupInfo,
            lpProcessInformation);

        DWORD dwError = GetLastError();

        if (bRet) {
            HandleCreatedProcess(lpProcessInformation);

            if (!(dwCreationFlags & CREATE_SUSPENDED)) {
                ResumeThread(lpProcessInformation->hThread);
            }

            VERBOSE(L"New process %u from CreateProcessW( app=%s, cmd=%s )",
                lpProcessInformation->dwProcessId,
                lpApplicationName ? lpApplicationName : L"(NULL)",
                lpCommandLine ? lpCommandLine : L"(NULL)");
        }
        else {
            VERBOSE(L"CreateProcessW failed, GetLastError=%u", dwError);
        }

        SetLastError(dwError);
    }
    __finally {
        InterlockedDecrement(&pThis->nHookProcCallCounter);
    }

    return bRet;
}

BOOL WINAPI NewProcessInjector::CreateProcessA_Hook(
    LPCSTR lpApplicationName,
    LPSTR lpCommandLine,
    LPSECURITY_ATTRIBUTES lpProcessAttributes,
    LPSECURITY_ATTRIBUTES lpThreadAttributes,
    BOOL bInheritHandles,
    DWORD dwCreationFlags,
    LPVOID lpEnvironment,
    LPCSTR lpCurrentDirectory,
    LPSTARTUPINFOA lpStartupInfo,
    LPPROCESS_INFORMATION lpProcessInformation)
{
    InterlockedIncrement(&pThis->nHookProcCallCounter);

    BOOL bRet = FALSE;
    __try {
        DWORD dwNewCreationFlags = dwCreationFlags | CREATE_SUSPENDED;

        bRet = pThis->originalCreateProcessA(
            lpApplicationName,
            lpCommandLine,
            lpProcessAttributes,
            lpThreadAttributes,
            bInheritHandles,
            dwNewCreationFlags,
            lpEnvironment,
            lpCurrentDirectory,
            lpStartupInfo,
            lpProcessInformation);

        DWORD dwError = GetLastError();

        if (bRet) {
            HandleCreatedProcess(lpProcessInformation);

            if (!(dwCreationFlags & CREATE_SUSPENDED)) {
                ResumeThread(lpProcessInformation->hThread);
            }

            // convert application/commandline to wide for log
            VERBOSE(L"New process %u from CreateProcessA( app=%S, cmd=%S )",
                lpProcessInformation->dwProcessId,
                lpApplicationName ? lpApplicationName : "(NULL)",
                lpCommandLine ? lpCommandLine : "(NULL)");
        }
        else {
            VERBOSE(L"CreateProcessA failed, GetLastError=%u", dwError);
        }

        SetLastError(dwError);
    }
    __finally {
        InterlockedDecrement(&pThis->nHookProcCallCounter);
    }

    return bRet;
}

// Simple ShellExecuteEx hooks - if ShellExecuteEx launches a process we try to capture its PROCESS_INFORMATION.
BOOL WINAPI NewProcessInjector::ShellExecuteExW_Hook(LPSHELLEXECUTEINFOW pExecInfo)
{
    typedef BOOL(WINAPI* ShellExecuteExW_t)(LPSHELLEXECUTEINFOW);
    static ShellExecuteExW_t pOriginal = (ShellExecuteExW_t)NULL;

    // If pOriginal not set, try to get it via GetProcAddress from shell32
    if (!pOriginal) {
        HMODULE hShell32 = GetModuleHandle(L"shell32.dll");
        if (hShell32) pOriginal = (ShellExecuteExW_t)GetProcAddress(hShell32, "ShellExecuteExW");
    }

    BOOL ret = FALSE;
    if (pOriginal) {
        ret = pOriginal(pExecInfo);
        if (ret && pExecInfo && (pExecInfo->fMask & SEE_MASK_NOCLOSEPROCESS) && pExecInfo->hProcess) {
            // We have a process handle; try to get PROCESS_INFORMATION by waiting zero time.
            DWORD pid = GetProcessId(pExecInfo->hProcess);
            if (pid != 0) {
                // Build a fake PROCESS_INFORMATION to hand to our handler.
                PROCESS_INFORMATION pi = { 0 };
                pi.hProcess = pExecInfo->hProcess;
                // Duplicate the handle so our handler can close it independently.
                DuplicateHandle(GetCurrentProcess(), pExecInfo->hProcess, GetCurrentProcess(), &pi.hProcess, 0, FALSE, DUPLICATE_SAME_ACCESS);
                pi.dwProcessId = pid;
                // Not ideal for thread fields but Handler only uses hProcess and dwProcessId for reporting.
                HandleCreatedProcess(&pi);
            }
        }
    }

    return ret;
}

BOOL WINAPI NewProcessInjector::ShellExecuteExA_Hook(LPSHELLEXECUTEINFOA pExecInfo)
{
    typedef BOOL(WINAPI* ShellExecuteExA_t)(LPSHELLEXECUTEINFOA);
    static ShellExecuteExA_t pOriginal = (ShellExecuteExA_t)NULL;

    if (!pOriginal) {
        HMODULE hShell32 = GetModuleHandle(L"shell32.dll");
        if (hShell32) pOriginal = (ShellExecuteExA_t)GetProcAddress(hShell32, "ShellExecuteExA");
    }

    BOOL ret = FALSE;
    if (pOriginal) {
        ret = pOriginal(pExecInfo);
        if (ret && pExecInfo && (pExecInfo->fMask & SEE_MASK_NOCLOSEPROCESS) && pExecInfo->hProcess) {
            DWORD pid = GetProcessId(pExecInfo->hProcess);
            if (pid != 0) {
                PROCESS_INFORMATION pi = { 0 };
                pi.hProcess = pExecInfo->hProcess;
                DuplicateHandle(GetCurrentProcess(), pExecInfo->hProcess, GetCurrentProcess(), &pi.hProcess, 0, FALSE, DUPLICATE_SAME_ACCESS);
                pi.dwProcessId = pid;
                HandleCreatedProcess(&pi);
            }
        }
    }

    return ret;
}

void NewProcessInjector::HandleCreatedProcess(LPPROCESS_INFORMATION lpProcessInformation)
{
    try {
        wil::unique_mutex_nothrow mutex(CreateProcessInitAPCMutex(pThis->hSessionManagerProcess, lpProcessInformation->dwProcessId, FALSE));
        if (GetLastError() == ERROR_ALREADY_EXISTS) {
            // Make sure the main thread doesn't begin execution before the
            // APC is queued.
            THROW_LAST_ERROR_IF(WaitForSingleObject(mutex.get(), INFINITE) == WAIT_FAILED);
            ReleaseMutex(mutex.get());
            return;
        }

        DllInject::DllInject(lpProcessInformation->hProcess, lpProcessInformation->hThread, pThis->hSessionManagerProcess, mutex.get());
        VERBOSE(L"DllInject succeeded for new process %u", lpProcessInformation->dwProcessId);

        // After successful injection, send process create info to HIPS via shared memory + WM_COPYDATA.
        PROCESS_CREATE_INFO pci = { 0 };
        pci.dwVersion = 1;
        pci.dwSharedMemId = GetCurrentProcessId();
        pci.lpStartupInfo = nullptr;
        pci.lpProcessInformation = nullptr;
        pci.dwCreationFlags = 0;
        pci.lpCommandLine = nullptr;

        // Parent process path (current process)
        char parentPath[MAX_PATH] = { 0 };
        if (GetModuleFileNameA(nullptr, parentPath, MAX_PATH) != 0) {
            strcpy_s(pci.szParentProcessPath, parentPath);
        }
        else {
            pci.szParentProcessPath[0] = '\0';
        }

        // Child process path: try to query from the new process
        WCHAR childPathW[MAX_PATH] = { 0 };
        DWORD cch = ARRAYSIZE(childPathW);
        if (QueryFullProcessImageNameW(lpProcessInformation->hProcess, 0, childPathW, &cch)) {
            // Convert to ANSI using ACP to match HIPS expectation (fromLocal8Bit)
            WideCharToMultiByte(CP_ACP, 0, childPathW, -1, pci.szChildProcessPath, MAX_PATH, nullptr, nullptr);
        }
        else {
            pci.szChildProcessPath[0] = '\0';
            VERBOSE(L"QueryFullProcessImageNameW failed for pid=%u, error=%u", lpProcessInformation->dwProcessId, GetLastError());
        }

        // Create unique shared mem and write
        char sharedMemName[MAX_PATH] = { 0 };
        HANDLE hFileMap = nullptr;
        if (CreateAndWriteSharedMem(pci, sharedMemName, MAX_PATH, &hFileMap)) {
            HWND hipsHwnd = FindHipsBackgroundWindow();
            if (hipsHwnd) {
                if (SendSharedMemNameToHips(hipsHwnd, sharedMemName)) {
                    VERBOSE(L"Sent shared mem name to HIPS: %S", sharedMemName);
                }
                else {
                    LOG(L"SendSharedMemNameToHips failed for '%S' (pid=%u)", sharedMemName, lpProcessInformation->dwProcessId);
                }
            }
            else {
                VERBOSE(L"HIPS background window not found, cannot send process info (pid=%u)", lpProcessInformation->dwProcessId);
            }

            // Close the mapping handle after attempting to notify HIPS. The HIPS process should
            // open the mapping while this handle is still valid.
            CloseHandle(hFileMap);
        }
        else {
            LOG(L"CreateAndWriteSharedMem failed for pid=%u", lpProcessInformation->dwProcessId);
        }
    }
    catch (const std::exception& e) {
        LOG(L"Error for new process %u: %S", lpProcessInformation->dwProcessId, e.what());
    }
}

HANDLE NewProcessInjector::CreateProcessInitAPCMutex(HANDLE sessionManagerProcess, DWORD processId, BOOL initialOwner)
{
    DWORD dwSessionManagerProcessId = GetProcessId(sessionManagerProcess);
    THROW_LAST_ERROR_IF(dwSessionManagerProcessId == 0);

    wil::unique_private_namespace_close privateNamespace;
    if (dwSessionManagerProcessId != GetCurrentProcessId()) {
        privateNamespace = SessionPrivateNamespace::Open(dwSessionManagerProcessId);
    }

    WCHAR szMutexName[SessionPrivateNamespace::PrivateNamespaceMaxLen + sizeof("\\ProcessInitAPCMutex-pid=1234567890")];
    int mutexNamePos = SessionPrivateNamespace::MakeName(szMutexName, dwSessionManagerProcessId);
    swprintf_s(szMutexName + mutexNamePos, ARRAYSIZE(szMutexName) - mutexNamePos,
        L"\\ProcessInitAPCMutex-pid=%u", processId);

    wil::unique_hlocal secDesc;
    THROW_IF_WIN32_BOOL_FALSE(GetFullAccessSecurityDescriptor(&secDesc, nullptr));

    SECURITY_ATTRIBUTES secAttr = { sizeof(SECURITY_ATTRIBUTES) };
    secAttr.lpSecurityDescriptor = secDesc.get();
    secAttr.bInheritHandle = FALSE;

    wil::unique_mutex_nothrow mutex(CreateMutex(&secAttr, initialOwner, szMutexName));
    THROW_LAST_ERROR_IF_NULL(mutex);

    return mutex.release();
}
