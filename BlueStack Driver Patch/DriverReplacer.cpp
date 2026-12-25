#include "DriverReplacer.h"
#include <winsvc.h>
#include <shlwapi.h>
#include <tlhelp32.h>
#include <string>
#include <vector>

#pragma comment(lib, "shlwapi.lib")

// ======================= Config =======================
#define TARGET_DIR   L"C:\\Program Files\\BlueStacks_msi5"
#define TARGET_SYS   L"C:\\Program Files\\BlueStacks_msi5\\BstkDrv_msi5.sys"
#define TARGET_DLL   L"C:\\Program Files\\BlueStacks_msi5\\BstkVMM.dll"

// Marker used to auto-detect the driver service by its ImagePath
#define SVC_MARKER   L"BstkDrv_msi5"

// Fallback name — used only if auto-detect fails
#define SVC_FALLBACK L"BstkDrv"

// Resource IDs (must match Resources.rc)
#define IDR_BSTKDRV_MSI5   101
#define IDR_BSTKVMM_DLL    102

// ======================= Global state =======================
static std::wstring g_svcName;   // resolved at runtime

// ======================= Helpers =======================
static const wchar_t* SvcStateName(DWORD s)
{
    switch (s) {
    case SERVICE_STOPPED:          return L"STOPPED";
    case SERVICE_START_PENDING:    return L"START_PENDING";
    case SERVICE_STOP_PENDING:     return L"STOP_PENDING";
    case SERVICE_RUNNING:          return L"RUNNING";
    case SERVICE_CONTINUE_PENDING: return L"CONTINUE_PENDING";
    case SERVICE_PAUSE_PENDING:    return L"PAUSE_PENDING";
    case SERVICE_PAUSED:           return L"PAUSED";
    }
    return L"UNKNOWN";
}

static bool QueryState(SC_HANDLE hSvc, DWORD& outState)
{
    SERVICE_STATUS_PROCESS ssp = { 0 };
    DWORD needed = 0;
    if (!QueryServiceStatusEx(hSvc, SC_STATUS_PROCESS_INFO,
        (LPBYTE)&ssp, sizeof(ssp), &needed))
        return false;
    outState = ssp.dwCurrentState;
    return true;
}

// Find the first driver service whose ImagePath contains `needle`
static std::wstring FindServiceByImagePath(const wchar_t* needle)
{
    std::wstring found;
    SC_HANDLE hSCM = OpenSCManagerW(NULL, NULL, SC_MANAGER_ENUMERATE_SERVICE);
    if (!hSCM) return found;

    DWORD bytesNeeded = 0, servicesReturned = 0, resumeHandle = 0;
    EnumServicesStatusExW(hSCM, SC_ENUM_PROCESS_INFO, SERVICE_DRIVER,
        SERVICE_STATE_ALL, NULL, 0, &bytesNeeded,
        &servicesReturned, &resumeHandle, NULL);
    if (GetLastError() != ERROR_MORE_DATA) {
        CloseServiceHandle(hSCM);
        return found;
    }

    std::vector<BYTE> buf(bytesNeeded);
    if (EnumServicesStatusExW(hSCM, SC_ENUM_PROCESS_INFO, SERVICE_DRIVER,
        SERVICE_STATE_ALL, buf.data(), bytesNeeded,
        &bytesNeeded, &servicesReturned,
        &resumeHandle, NULL))
    {
        auto* svcs = reinterpret_cast<LPENUM_SERVICE_STATUS_PROCESSW>(buf.data());
        for (DWORD i = 0; i < servicesReturned; ++i) {
            SC_HANDLE hSvc = OpenServiceW(hSCM, svcs[i].lpServiceName,
                SERVICE_QUERY_CONFIG);
            if (!hSvc) continue;

            DWORD cfgSize = 0;
            QueryServiceConfigW(hSvc, NULL, 0, &cfgSize);
            std::vector<BYTE> cfgBuf(cfgSize ? cfgSize : 8192);
            auto* cfg = reinterpret_cast<LPQUERY_SERVICE_CONFIGW>(cfgBuf.data());
            if (QueryServiceConfigW(hSvc, cfg, (DWORD)cfgBuf.size(), &cfgSize)) {
                if (cfg->lpBinaryPathName &&
                    wcsstr(cfg->lpBinaryPathName, needle))
                {
                    found = svcs[i].lpServiceName;
                    CloseServiceHandle(hSvc);
                    break;
                }
            }
            CloseServiceHandle(hSvc);
        }
    }
    CloseServiceHandle(hSCM);
    return found;
}

// ======================= Service control =======================
static bool WaitForStopped(SC_HANDLE hSvc, DWORD timeoutMs)
{
    LOG_INFO(L"Waiting up to %lu ms for service to stop...", timeoutMs);
    DWORD waited = 0;
    while (waited < timeoutMs) {
        DWORD st = 0;
        if (QueryState(hSvc, st) && st == SERVICE_STOPPED) {
            LOG_OK(L"Service state = STOPPED (after %lu ms)", waited);
            return true;
        }
        Sleep(250);
        waited += 250;
    }
    DWORD st = 0;
    QueryState(hSvc, st);
    LOG_WARN(L"Timeout. Final state = %ls", SvcStateName(st));
    return false;
}

static bool StopService()
{
    if (g_svcName.empty()) {
        LOG_WARN(L"No driver service to stop (nothing matched %ls).", SVC_MARKER);
        return true;
    }

    LOG_INFO(L"Opening Service Control Manager...");
    SC_HANDLE hSCM = OpenSCManagerW(NULL, NULL, SC_MANAGER_CONNECT);
    if (!hSCM) { LogLastError(L"OpenSCManagerW"); return false; }
    LOG_OK(L"SCM opened.");

    LOG_INFO(L"Opening service \"%ls\"...", g_svcName.c_str());
    SC_HANDLE hSvc = OpenServiceW(hSCM, g_svcName.c_str(),
        SERVICE_STOP | SERVICE_QUERY_STATUS);
    if (!hSvc) {
        DWORD err = GetLastError();
        if (err == ERROR_SERVICE_DOES_NOT_EXIST) {
            LOG_WARN(L"Service \"%ls\" not installed.", g_svcName.c_str());
            CloseServiceHandle(hSCM);
            return true;
        }
        LogLastError(L"OpenServiceW");
        CloseServiceHandle(hSCM);
        return false;
    }
    LOG_OK(L"Service handle acquired.");

    DWORD st = 0;
    if (QueryState(hSvc, st))
        LOG_INFO(L"Current state: %ls", SvcStateName(st));

    if (st == SERVICE_STOPPED) {
        LOG_INFO(L"Service already stopped.");
        CloseServiceHandle(hSvc);
        CloseServiceHandle(hSCM);
        return true;
    }

    LOG_INFO(L"Sending SERVICE_CONTROL_STOP...");
    SERVICE_STATUS ss = { 0 };
    BOOL  ok = ControlService(hSvc, SERVICE_CONTROL_STOP, &ss);
    DWORD err = GetLastError();

    bool result = ok ||
        err == ERROR_SERVICE_NOT_ACTIVE ||
        err == ERROR_SERVICE_CANNOT_ACCEPT_CTRL;

    if (ok) LOG_OK(L"Stop request accepted.");
    else if (result) LOG_WARN(L"ControlService returned code %lu (treated as OK).", err);
    else LogLastError(L"ControlService(STOP)");

    if (result) WaitForStopped(hSvc, 15000);

    CloseServiceHandle(hSvc);
    CloseServiceHandle(hSCM);
    return result;
}

static bool StartService()
{
    if (g_svcName.empty()) {
        LOG_WARN(L"No driver service to start.");
        return true;
    }

    LOG_INFO(L"Re-opening SCM to start service...");
    SC_HANDLE hSCM = OpenSCManagerW(NULL, NULL, SC_MANAGER_CONNECT);
    if (!hSCM) { LogLastError(L"OpenSCManagerW"); return false; }

    SC_HANDLE hSvc = OpenServiceW(hSCM, g_svcName.c_str(), SERVICE_START);
    if (!hSvc) { LogLastError(L"OpenServiceW(START)"); CloseServiceHandle(hSCM); return false; }

    LOG_INFO(L"Starting service \"%ls\"...", g_svcName.c_str());
    BOOL  ok = StartServiceW(hSvc, 0, NULL);
    DWORD err = GetLastError();
    bool  result = ok || err == ERROR_SERVICE_ALREADY_RUNNING;

    if (ok) LOG_OK(L"Service start request accepted.");
    else if (err == ERROR_SERVICE_ALREADY_RUNNING) LOG_WARN(L"Service already running.");
    else LogLastError(L"StartServiceW");

    CloseServiceHandle(hSvc);
    CloseServiceHandle(hSCM);
    return result;
}

// Disable the driver so it doesn't lock the file on next boot
static void DisableServiceForReboot()
{
    if (g_svcName.empty()) return;
    SC_HANDLE hSCM = OpenSCManagerW(NULL, NULL, SC_MANAGER_CONNECT);
    if (!hSCM) return;
    SC_HANDLE hSvc = OpenServiceW(hSCM, g_svcName.c_str(), SERVICE_CHANGE_CONFIG);
    if (hSvc) {
        if (ChangeServiceConfigW(hSvc, SERVICE_NO_CHANGE, SERVICE_DISABLED,
            SERVICE_NO_CHANGE, NULL, NULL, NULL, NULL,
            NULL, NULL, NULL))
            LOG_WARN(L"Service \"%ls\" set to DISABLED — re-enable after reboot.",
                g_svcName.c_str());
        else
            LogLastError(L"ChangeServiceConfigW");
        CloseServiceHandle(hSvc);
    }
    CloseServiceHandle(hSCM);
}

// Re-enable a previously disabled service (called at program start)
static void ReEnableServiceIfDisabled()
{
    if (g_svcName.empty()) return;
    SC_HANDLE hSCM = OpenSCManagerW(NULL, NULL, SC_MANAGER_CONNECT);
    if (!hSCM) return;
    SC_HANDLE hSvc = OpenServiceW(hSCM, g_svcName.c_str(),
        SERVICE_CHANGE_CONFIG | SERVICE_QUERY_CONFIG);
    if (hSvc) {
        DWORD cfgSize = 0;
        QueryServiceConfigW(hSvc, NULL, 0, &cfgSize);
        std::vector<BYTE> cfgBuf(cfgSize ? cfgSize : 8192);
        auto* cfg = reinterpret_cast<LPQUERY_SERVICE_CONFIGW>(cfgBuf.data());
        if (QueryServiceConfigW(hSvc, cfg, (DWORD)cfgBuf.size(), &cfgSize)) {
            if (cfg->dwStartType == SERVICE_DISABLED) {
                LOG_WARN(L"Service \"%ls\" is DISABLED — re-enabling to SYSTEM.",
                    g_svcName.c_str());
                ChangeServiceConfigW(hSvc, SERVICE_NO_CHANGE, SERVICE_SYSTEM_START,
                    SERVICE_NO_CHANGE, NULL, NULL, NULL, NULL,
                    NULL, NULL, NULL);
            }
        }
        CloseServiceHandle(hSvc);
    }
    CloseServiceHandle(hSCM);
}

// ======================= Kill processes =======================
static void KillBlockers()
{
    static const wchar_t* kNames[] = {
        L"HD-Player.exe",
        L"BstkSVC.exe",
        L"BlueStacks.exe",
        L"BlueStacksServices.exe",
        L"BstkDrvSvc.exe",
        L"HD-Frontend.exe",
    };

    LOG_INFO(L"Scanning processes that may lock BstkVMM.dll...");

    HANDLE hSnap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (hSnap == INVALID_HANDLE_VALUE) {
        LogLastError(L"CreateToolhelp32Snapshot");
        return;
    }

    int killed = 0;
    PROCESSENTRY32W pe = { sizeof(pe) };
    if (Process32FirstW(hSnap, &pe)) {
        do {
            for (auto* name : kNames) {
                if (_wcsicmp(pe.szExeFile, name) == 0) {
                    LOG_INFO(L"Found process: %ls (PID %lu) — terminating...",
                        pe.szExeFile, pe.th32ProcessID);
                    HANDLE hProc = OpenProcess(PROCESS_TERMINATE, FALSE, pe.th32ProcessID);
                    if (!hProc) {
                        LOG_WARN(L"Cannot open PID %lu", pe.th32ProcessID);
                        break;
                    }
                    if (TerminateProcess(hProc, 0)) {
                        WaitForSingleObject(hProc, 5000);
                        LOG_OK(L"Terminated %ls", pe.szExeFile);
                        killed++;
                    }
                    else {
                        LogLastError(L"TerminateProcess");
                    }
                    CloseHandle(hProc);
                    break;
                }
            }
        } while (Process32NextW(hSnap, &pe));
    }
    CloseHandle(hSnap);

    if (killed == 0) LOG_INFO(L"No blocking processes found.");
    else             LOG_INFO(L"Terminated %d process(es).", killed);

    LOG_INFO(L"Waiting 1.5s for OS to release file handles...");
    Sleep(1500);
}

// ======================= File helpers =======================
static bool ExtractResourceToFile(LPCWSTR outPath, int resId)
{
    LOG_INFO(L"Looking up resource ID %d...", resId);
    HRSRC hRes = FindResourceW(NULL, MAKEINTRESOURCEW(resId), RT_RCDATA);
    if (!hRes) { LogLastError(L"FindResourceW"); return false; }

    HGLOBAL hGlob = LoadResource(NULL, hRes);
    if (!hGlob) { LogLastError(L"LoadResource"); return false; }

    DWORD size = SizeofResource(NULL, hRes);
    const void* data = LockResource(hGlob);
    if (!data || size == 0) { LOG_ERR(L"Empty resource %d", resId); return false; }

    LOG_INFO(L"Resource size = %lu bytes. Writing to: %ls", size, outPath);
    HANDLE hFile = CreateFileW(outPath, GENERIC_WRITE, 0, NULL,
        CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (hFile == INVALID_HANDLE_VALUE) { LogLastError(L"CreateFileW"); return false; }

    DWORD written = 0;
    BOOL  ok = WriteFile(hFile, data, size, &written, NULL);
    CloseHandle(hFile);
    if (!ok || written != size) { LogLastError(L"WriteFile"); return false; }

    LOG_OK(L"Wrote %lu bytes to %ls", written, outPath);
    return true;
}

// ---- Finish a pending ".new" swap from a previous run ----
static void FinishPendingSwap(LPCWSTR target, LPCWSTR targetNew)
{
    if (!PathFileExistsW(targetNew)) return;

    LOG_WARN(L"Pending .new file found: %ls", targetNew);

    if (!PathFileExistsW(target)) {
        // Original is gone — just rename .new -> target
        if (MoveFileW(targetNew, target))
            LOG_OK(L"Pending swap completed: %ls", target);
        else
            LogLastError(L"MoveFileW(pending)");
    }
    else {
        // Original still there — maybe unlocked now
        if (DeleteFileW(target)) {
            if (MoveFileW(targetNew, target))
                LOG_OK(L"Pending swap completed: %ls", target);
            else
                LogLastError(L"MoveFileW(pending after delete)");
        }
        else {
            LOG_INFO(L"Original still present. Will retry after reboot.");
        }
    }
}

static bool ReplaceFile(LPCWSTR target, int resId)
{
    LOG_INFO(L"---- Replacing: %ls ----", target);

    // Backup old file as <name>.bck
    std::wstring bak = target; bak += L".bck";
    if (PathFileExistsW(target)) {
        LOG_INFO(L"Backup existing -> %ls", bak.c_str());
        if (CopyFileW(target, bak.c_str(), FALSE))
            LOG_OK(L"Backup OK.");
        else
            LogLastError(L"CopyFileW (backup)");
    }
    else {
        LOG_WARN(L"Target does not exist (skipping backup).");
    }

    if (!DeleteFileW(target)) {
        DWORD err = GetLastError();
        if (err != ERROR_FILE_NOT_FOUND) {
            LOG_WARN(L"Delete failed (code=%lu). File is locked.", err);
            LOG_WARN(L"Scheduling replacement on next reboot...");

            std::wstring tmp = target; tmp += L".new";
            if (!ExtractResourceToFile(tmp.c_str(), resId)) return false;

            // Disable the driver service so it doesn't grab the file on boot
            DisableServiceForReboot();

            if (MoveFileExW(target, NULL, MOVEFILE_DELAY_UNTIL_REBOOT))
                LOG_OK(L"Old file will be deleted on reboot.");
            else
                LogLastError(L"MoveFileExW(delete)");

            if (MoveFileExW(tmp.c_str(), target,
                MOVEFILE_REPLACE_EXISTING | MOVEFILE_DELAY_UNTIL_REBOOT))
                LOG_OK(L"New file will be moved into place on reboot.");
            else
                LogLastError(L"MoveFileExW(rename)");

            return true;
        }
    }
    else {
        LOG_OK(L"Old file deleted.");
    }

    if (!ExtractResourceToFile(target, resId)) {
        LOG_WARN(L"Rolling back from backup...");
        CopyFileW(bak.c_str(), target, FALSE);
        return false;
    }
    LOG_OK(L"File replaced: %ls", target);
    return true;
}

// ======================= Public entry =======================
bool DriverReplacer_Run()
{
    LOG_INFO(L"Checking target folder: %ls", TARGET_DIR);
    if (!PathFileExistsW(TARGET_DIR)) {
        LOG_ERR(L"Target folder does not exist.");
        return false;
    }
    LOG_OK(L"Target folder exists.");

    // ---- Detect the actual driver service ----
    LOG_INFO(L"Detecting driver service pointing to %ls...", SVC_MARKER);
    g_svcName = FindServiceByImagePath(SVC_MARKER);
    if (!g_svcName.empty()) {
        LOG_OK(L"Detected driver service: %ls", g_svcName.c_str());
    }
    else {
        LOG_WARN(L"No service found via ImagePath. Trying fallback \"%ls\"...",
            SVC_FALLBACK);
        g_svcName = SVC_FALLBACK;
    }

    // If a previous run disabled the service, bring it back
    ReEnableServiceIfDisabled();

    // ---- Handle pending .new files from previous run ----
    {
        std::wstring sysNew = TARGET_SYS; sysNew += L".new";
        std::wstring dllNew = TARGET_DLL; dllNew += L".new";
        FinishPendingSwap(TARGET_SYS, sysNew.c_str());
        FinishPendingSwap(TARGET_DLL, dllNew.c_str());
    }

    LOG_INFO(L"--- Step 1: Stop driver service ---");
    if (!StopService()) { LOG_ERR(L"StopService failed."); return false; }
    Sleep(500);

    LOG_INFO(L"--- Step 2: Kill processes holding the DLL ---");
    KillBlockers();

    LOG_INFO(L"--- Step 3: Replace BstkDrv_msi5.sys ---");
    bool okSys = ReplaceFile(TARGET_SYS, IDR_BSTKDRV_MSI5);

    LOG_INFO(L"--- Step 4: Replace BstkVMM.dll ---");
    bool okDll = ReplaceFile(TARGET_DLL, IDR_BSTKVMM_DLL);

    LOG_INFO(L"--- Step 5: Restart driver service ---");
    if (okSys) StartService();
    else       LOG_WARN(L"Skipping service start (sys replace failed).");

    return okSys && okDll;
}