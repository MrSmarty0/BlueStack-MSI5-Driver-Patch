#include <windows.h>
#include <cstdio>
#include <cwchar>
#include "DriverReplacer.h"

int wmain()
{
    SetConsoleTitleW(L"BlueStacks Driver Patch");

    LOG_INFO(L"===== BlueStacks Driver Patch =====");
    LOG_INFO(L"Target : C:\\Program Files\\BlueStacks_msi5");
    LOG_INFO(L"Files  : BstkDrv_msi5.sys, BstkVMM.dll");

    // --- Admin check ---
    BOOL isAdmin = FALSE;
    PSID admins = NULL;
    SID_IDENTIFIER_AUTHORITY ntAuth = SECURITY_NT_AUTHORITY;
    if (AllocateAndInitializeSid(&ntAuth, 2,
        SECURITY_BUILTIN_DOMAIN_RID, DOMAIN_ALIAS_RID_ADMINS,
        0, 0, 0, 0, 0, 0, &admins))
    {
        CheckTokenMembership(NULL, admins, &isAdmin);
        FreeSid(admins);
    }
    if (!isAdmin) {
        LOG_ERR(L"This program must be run as Administrator.");
        LOG_INFO(L"Right-click the .exe -> Run as administrator.");
        std::wprintf(L"\nPress Enter to exit...");
        std::getwchar();
        return 1;
    }
    LOG_OK(L"Running with Administrator privileges.");

    bool ok = DriverReplacer_Run();

    if (ok) {
        LOG_OK(L"===== SUCCESS =====");
        LOG_OK(L"BstkDrv_msi5.sys and BstkVMM.dll were replaced.");
        LOG_INFO(L"If a file was locked, the swap will complete on next reboot.");
    }
    else {
        LOG_ERR(L"===== FAILED =====");
    }

    std::wprintf(L"\nPress Enter to exit...");
    std::getwchar();
    return ok ? 0 : 1;
}