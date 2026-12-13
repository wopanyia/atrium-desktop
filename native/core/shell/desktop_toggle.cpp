#include "shell/desktop_toggle.h"

#include "log.h"
#include "shell/keyboard_hook.h"

#include <commctrl.h>

#include <algorithm>
#include <cstdlib>
#include <utility>

namespace atrium {

namespace {

// The shell's own "show desktop icons" command, as the desktop's View menu sends it (0x7402).
constexpr WPARAM kToggleDesktopIcons = 0x7402;

// The view the icons hang under: Progman's, or that of one of the WorkerW windows Explorer uses when a
// wallpaper slideshow (or a different shell host) put the desktop there instead.
HWND DesktopDefView()
{
    HWND program = FindWindowW(L"Progman", nullptr);
    HWND view = program ? FindWindowExW(program, nullptr, L"SHELLDLL_DefView", nullptr) : nullptr;
    for (HWND worker = nullptr; !view;) {
        worker = FindWindowExW(nullptr, worker, L"WorkerW", nullptr);
        if (!worker)
            break;
        view = FindWindowExW(worker, nullptr, L"SHELLDLL_DefView", nullptr);
    }
    return view;
}

} // namespace

HWND DesktopIconView()
{
    const HWND view = DesktopDefView();
    if (!view)
        return nullptr;
    const HWND list = FindWindowExW(view, nullptr, L"SysListView32", nullptr);
    return list ? list : view;
}

bool DesktopIconsHidden()
{
    DWORD value = 0;
    DWORD size = sizeof(value);
    const LSTATUS status = RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Advanced", L"HideIcons",
                                        RRF_RT_REG_DWORD, nullptr, &value, &size);
    return status == ERROR_SUCCESS && value == 1;
}

void ToggleDesktopIcons()
{
    const HWND view = DesktopDefView();
    if (!view) {
        Log(L"desktop: no icon view to toggle (Explorer is not running?)");
        return;
    }
    DWORD_PTR result = 0;
    const LRESULT sent =
        SendMessageTimeoutW(view, WM_COMMAND, kToggleDesktopIcons, 0, SMTO_ABORTIFHUNG | SMTO_BLOCK, 1000, &result);
    if (!sent)
        Log(L"desktop: show/hide icons was not answered (%lu)", GetLastError());
    Log(L"desktop: icons %s", DesktopIconsHidden() ? L"hidden" : L"shown");
}

void DesktopDoubleClick::Set(bool on, HWND sink, UINT message)
{
    if (on) {
        if (token_ == 0 && sink)
            token_ = KeyboardHook::Instance().AddMouseDownWatcher(sink, message);
    } else if (token_ != 0) {
        KeyboardHook::Instance().RemoveMouseDownWatcher(std::exchange(token_, 0));
    }
    if (!on)
        waiting_ = false; // half a double click does not survive the switch
}

bool DesktopDoubleClick::OnClick(POINT screen)
{
    const HWND list = DesktopIconView();
    if (!list || WindowFromPoint(screen) != list) {
        waiting_ = false; // a window in front of it: its own clicks, not the desktop's
        return false;
    }
    POINT client = screen;
    ScreenToClient(list, &client);
    LVHITTESTINFO hit{};
    hit.pt = client;
    DWORD_PTR result = 0;
    if (SendMessageTimeoutW(list, LVM_HITTEST, 0, reinterpret_cast<LPARAM>(&hit), SMTO_ABORTIFHUNG | SMTO_BLOCK, 200, &result) &&
        hit.iItem != -1) {
        waiting_ = false; // an icon: its own double click opens it, and the desktop stays as it is
        return false;
    }
    const ULONGLONG now = GetTickCount64();
    const int slack = std::max(GetSystemMetrics(SM_CXDOUBLECLK), GetSystemMetrics(SM_CYDOUBLECLK));
    const bool second = waiting_ && now - lastTick_ <= ULONGLONG(GetDoubleClickTime()) &&
                        std::abs(screen.x - last_.x) <= slack && std::abs(screen.y - last_.y) <= slack;
    waiting_ = true;
    last_ = screen;
    lastTick_ = now;
    if (!second)
        return false;
    waiting_ = false; // a third click counts from the beginning again
    ToggleDesktopIcons();
    return true;
}

} // namespace atrium
