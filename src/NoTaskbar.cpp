#define UNICODE
#define _UNICODE
#include <windows.h>
#include <tlhelp32.h>
#include <shellapi.h>
#include <string>

namespace {
constexpr auto kRegPath = L"Software\\CaelestiaWin\\TaskbarRestore";

void savePriorState(DWORD priorState, bool active) {
    HKEY key = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, kRegPath, 0, nullptr, 0, KEY_SET_VALUE, nullptr, &key, nullptr) == ERROR_SUCCESS) {
        DWORD act = active ? 1 : 0;
        RegSetValueExW(key, L"PriorState", 0, REG_DWORD, reinterpret_cast<const BYTE *>(&priorState), sizeof(priorState));
        RegSetValueExW(key, L"Active", 0, REG_DWORD, reinterpret_cast<const BYTE *>(&act), sizeof(act));
        RegCloseKey(key);
    }
}

bool loadPriorState(DWORD &priorState) {
    DWORD active = 0, size = sizeof(active);
    if (RegGetValueW(HKEY_CURRENT_USER, kRegPath, L"Active", RRF_RT_REG_DWORD, nullptr, &active, &size) != ERROR_SUCCESS || !active)
        return false;
    size = sizeof(priorState);
    return RegGetValueW(HKEY_CURRENT_USER, kRegPath, L"PriorState", RRF_RT_REG_DWORD, nullptr, &priorState, &size) == ERROR_SUCCESS;
}

void clearRestoreFlag() {
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kRegPath, 0, KEY_SET_VALUE, &key) == ERROR_SUCCESS) {
        DWORD act = 0;
        RegSetValueExW(key, L"Active", 0, REG_DWORD, reinterpret_cast<const BYTE *>(&act), sizeof(act));
        RegCloseKey(key);
    }
}
}

static void taskbars(bool show) {
    for (auto cls : {L"Shell_TrayWnd",L"Shell_SecondaryTrayWnd"}) {
        HWND w=nullptr;
        while ((w=FindWindowExW(nullptr,w,cls,nullptr))) {
            if (!!IsWindowVisible(w)!=show)
                ShowWindowAsync(w,show ? SW_SHOWNOACTIVATE : SW_HIDE);
        }
    }
}

static HANDLE shell(const std::wstring &file, DWORD requiredPid) {
    HANDLE list=CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS,0);
    PROCESSENTRY32W e{sizeof(e)};
    HANDLE app=nullptr;
    if (list!=INVALID_HANDLE_VALUE) {
        for (BOOL more=Process32FirstW(list,&e); more; more=Process32NextW(list,&e)) {
            if (requiredPid && requiredPid!=e.th32ProcessID) continue;
            if (_wcsicmp(e.szExeFile,L"CaelestiaWin.exe")) continue;
            app=OpenProcess(SYNCHRONIZE|PROCESS_QUERY_LIMITED_INFORMATION,FALSE,e.th32ProcessID);
            if (!app) continue;
            wchar_t path[4096]; DWORD n=4096;
            if (QueryFullProcessImageNameW(app,0,path,&n) && !_wcsicmp(file.c_str(),path)) break;
            CloseHandle(app);
            app=nullptr;
        }
        CloseHandle(list);
    }
    if (app || requiredPid) return app;
    STARTUPINFOW si{sizeof(si)};
    PROCESS_INFORMATION process{};
    if (!CreateProcessW(file.c_str(),nullptr,nullptr,nullptr,FALSE,0,nullptr,nullptr,&si,&process)) return nullptr;
    CloseHandle(process.hThread);
    WaitForInputIdle(process.hProcess,5000);
    return process.hProcess;
}

int WINAPI wWinMain(HINSTANCE,HINSTANCE,PWSTR args,int) {
    const auto name=L"Local\\CaelestiaWin.RestoreTaskbar";
    if (!_wcsicmp(args,L"--restore")) {
        HANDLE signal=OpenEventW(EVENT_MODIFY_STATE,FALSE,name);
        if (signal) {
            SetEvent(signal);
            CloseHandle(signal);
            Sleep(180);
        } else {
            APPBARDATA data{sizeof(data)};
            data.hWnd=FindWindowW(L"Shell_TrayWnd",nullptr);
            DWORD savedPrior = 0;
            if (loadPriorState(savedPrior)) {
                if (!(savedPrior & ABS_AUTOHIDE)) {
                    data.lParam = savedPrior;
                    SHAppBarMessage(ABM_SETSTATE, &data);
                }
            } else {
                const auto state=SHAppBarMessage(ABM_GETSTATE,&data);
                if (state&ABS_AUTOHIDE) {
                    data.lParam=state&~ABS_AUTOHIDE;
                    SHAppBarMessage(ABM_SETSTATE,&data);
                }
            }
            clearRestoreFlag();
        }
        taskbars(true);
        return 0;
    }
    HANDLE stop=CreateEventW(nullptr,TRUE,FALSE,name);
    if (!stop || GetLastError()==ERROR_ALREADY_EXISTS) return 1;
    wchar_t path[4096]{};
    GetModuleFileNameW(nullptr,path,4096);
    std::wstring file(path);
    file.resize(file.find_last_of(L'\\')+1);
    bool watch=wcsncmp(args,L"--watch ",8)==0;
    DWORD pid=watch ? wcstoul(args+8,nullptr,10) : 0;
    if (watch && !pid) return 2;
    HANDLE app=shell(file+L"CaelestiaWin.exe",pid);
    if (!app) return 2;
    HANDLE handles[]={app,stop};
    APPBARDATA data{sizeof(data)};
    data.hWnd=FindWindowW(L"Shell_TrayWnd",nullptr);
    DWORD prior = static_cast<DWORD>(SHAppBarMessage(ABM_GETSTATE,&data));
    // If a previous guard was killed abnormally, inherit its saved original state instead of ABS_AUTOHIDE.
    DWORD recovered = 0;
    if (loadPriorState(recovered)) prior = recovered;
    savePriorState(prior, true);
    if (!(prior&ABS_AUTOHIDE)) {
        data.lParam=prior|ABS_AUTOHIDE;
        SHAppBarMessage(ABM_SETSTATE,&data);
    }
    while (WaitForMultipleObjects(2,handles,FALSE,120)==WAIT_TIMEOUT) {
        HANDLE reading=OpenEventW(SYNCHRONIZE,FALSE,L"Local\\CaelestiaWin.ReadTray");
        const bool allow=reading && WaitForSingleObject(reading,0)==WAIT_OBJECT_0;
        if (reading) CloseHandle(reading);
        if (!allow) taskbars(false);
    }
    taskbars(true);
    if (!(prior&ABS_AUTOHIDE)) {
        data.hWnd=FindWindowW(L"Shell_TrayWnd",nullptr);
        data.lParam=prior;
        SHAppBarMessage(ABM_SETSTATE,&data);
    }
    clearRestoreFlag();
    CloseHandle(app);
    CloseHandle(stop);
    return 0;
}
