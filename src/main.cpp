#include "plugin/UIPBRPlugin.h"

#include <windows.h>

BOOL WINAPI DllMain(HMODULE module, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(module);
        uipbr::Plugin::Instance().EarlyInstall();
    }
    return TRUE;
}
