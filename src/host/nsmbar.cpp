#include <windows.h>

int WINAPI WinMain(HINSTANCE instance, HINSTANCE, LPSTR, int) {
    wchar_t path[MAX_PATH];
    if (!GetModuleFileNameW(nullptr, path, MAX_PATH)) return 1;
    wchar_t* slash = wcsrchr(path, L'\\');
    if (!slash) return 1;
    size_t room = MAX_PATH - (size_t)(slash + 1 - path);
    if (room < 8) return 1;
    lstrcpynW(slash + 1, L"nsm.dll", (int)room);
    HMODULE module = LoadLibraryW(path);
    if (!module) return 1;
    typedef int(WINAPI * HostMain)(HINSTANCE);
    HostMain run = (HostMain)(void*)GetProcAddress(module, "DllRunTaskbarHost");
    if (!run) return 1;
    return run(instance);
}
