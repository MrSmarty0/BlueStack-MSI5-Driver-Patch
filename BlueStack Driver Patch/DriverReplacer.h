#pragma once
#include <windows.h>
#include <cstdio>
#include <cwchar>
#include <cstdarg>

// ======================= Logging =======================
enum LogLevel { LV_INFO, LV_OK, LV_WARN, LV_ERR };

inline void LogSetColor(LogLevel lv)
{
    HANDLE h = GetStdHandle(STD_OUTPUT_HANDLE);
    WORD c = FOREGROUND_RED | FOREGROUND_GREEN | FOREGROUND_BLUE;
    switch (lv) {
    case LV_INFO: c = FOREGROUND_RED | FOREGROUND_GREEN | FOREGROUND_BLUE; break;
    case LV_OK:   c = FOREGROUND_GREEN | FOREGROUND_INTENSITY; break;
    case LV_WARN: c = FOREGROUND_RED | FOREGROUND_GREEN | FOREGROUND_INTENSITY; break;
    case LV_ERR:  c = FOREGROUND_RED | FOREGROUND_INTENSITY; break;
    }
    SetConsoleTextAttribute(h, c);
}

inline void LogResetColor()
{
    HANDLE h = GetStdHandle(STD_OUTPUT_HANDLE);
    SetConsoleTextAttribute(h, FOREGROUND_RED | FOREGROUND_GREEN | FOREGROUND_BLUE);
}

inline const wchar_t* LogLevelTag(LogLevel lv)
{
    switch (lv) {
    case LV_INFO: return L"[INFO]";
    case LV_OK:   return L"[ OK ]";
    case LV_WARN: return L"[WARN]";
    case LV_ERR:  return L"[FAIL]";
    }
    return L"[    ]";
}

inline void LogMsg(LogLevel lv, const wchar_t* fmt, ...)
{
    LogSetColor(lv);
    std::wprintf(L"%ls ", LogLevelTag(lv));
    va_list ap;
    va_start(ap, fmt);
    std::vfwprintf(stdout, fmt, ap);
    va_end(ap);
    std::wprintf(L"\n");
    LogResetColor();
}

inline void LogLastError(const wchar_t* what)
{
    DWORD err = GetLastError();
    LPWSTR buf = nullptr;
    FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM |
        FORMAT_MESSAGE_IGNORE_INSERTS,
        nullptr, err, 0, (LPWSTR)&buf, 0, nullptr);
    LogMsg(LV_ERR, L"%ls failed (code=%lu): %ls",
        what, err, buf ? buf : L"(no message)");
    if (buf) LocalFree(buf);
}

#define LOG_INFO(...) LogMsg(LV_INFO, __VA_ARGS__)
#define LOG_OK(...)   LogMsg(LV_OK,   __VA_ARGS__)
#define LOG_WARN(...) LogMsg(LV_WARN, __VA_ARGS__)
#define LOG_ERR(...)  LogMsg(LV_ERR,  __VA_ARGS__)

// ======================= Public API =======================
bool DriverReplacer_Run();