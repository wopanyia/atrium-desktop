#include "shell/desktop_toggle.h"

#include "log.h"
#include "shell/keyboard_hook.h"

#include <commctrl.h>

#include <algorithm>
#include <atomic>
#include <cstdlib>
#include <thread>
#include <utility>

namespace atrium {

namespace {

// The shell's own "show desktop icons" command, as the desktop's View menu sends it (0x7402).
constexpr WPARAM kToggleDesktopIcons = 0x7402;
// The list view's own hit test: the item under a point of its client area, -1 for none.
constexpr UINT kListViewHitTest = LVM_FIRST + 18; // LVM_HITTEST
// How long a toggle is waited for when it is logged, and the least time between two of them.
constexpr DWORD kSettleMs = 900, kSettleStepMs = 25, kMinToggleGapMs = 400;

std::atomic<HWND> g_view{nullptr}; // the def view seen last, so a click costs no search while it stands
std::atomic<ULONGLONG> g_lastToggle{0}; // when a toggle last began
std::atomic<bool> g_toggleRunning{false};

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

// Explorer restarts; the view found last is reused only while it still is a window.
HWND CachedDefView()
{
    const HWND cached = g_view.load(std::memory_order_relaxed);
    if (cached && IsWindow(cached))
        return cached;
    const HWND view = DesktopDefView();
    g_view.store(view, std::memory_order_relaxed);
    return view;
}

// The hit test and the toggle, on a worker: Explorer is another process and may be busy with a
// wallpaper change, a drag or a menu — waiting for it on the UI thread would stall the bar.
void ToggleIfEmpty(POINT screen)
{
    g_toggleRunning = true;
    // Let the two clicks reach the desktop first: the view is looked at and changed after Explorer has
    // taken the double click, not in the middle of it.
    Sleep(120);
    const std::optional<bool> icon = DesktopPointHoldsIcon(screen);
    if (!icon)
        Log(L"desktop: the icon view could not be asked about the click; left as it is");
    else if (!*icon) // the empty space of the desktop, and nothing under it: the icons go, or come back
        ToggleDesktopIcons();
    // else an icon: its own double click opens it, and the desktop stays as it is
    g_toggleRunning = false;
}

} // namespace

HWND DesktopIconView()
{
    const HWND view = CachedDefView();
    // The list the icons are items of; the view without it answers no hit test, so none is asked.
    return view ? FindWindowExW(view, nullptr, L"SysListView32", nullptr) : nullptr;
}

bool DesktopIconsHidden()
{
    DWORD value = 0;
    DWORD size = sizeof(value);
    const LSTATUS status = RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Advanced", L"HideIcons",
                                        RRF_RT_REG_DWORD, nullptr, &value, &size);
    return status == ERROR_SUCCESS && value == 1;
}

std::optional<bool> DesktopPointHoldsIcon(POINT screen)
{
    const HWND list = DesktopIconView();
    if (!list || !IsWindow(list))
        return std::nullopt;
    POINT client = screen;
    if (!ScreenToClient(list, &client))
        return std::nullopt;
    DWORD pid = 0;
    GetWindowThreadProcessId(list, &pid);
    if (!pid)
        return std::nullopt;
    // The list lives in Explorer's address space, and LVM_HITTEST is above WM_USER: Windows would pass
    // the message's struct along unread, and Explorer would write its answer wherever Atrium's pointer
    // happened to land in Explorer — an access violation that takes the shell down. So the struct is
    // laid out inside Explorer, and the message carries that address instead.
    HANDLE process = OpenProcess(PROCESS_VM_OPERATION | PROCESS_VM_READ | PROCESS_VM_WRITE, FALSE, pid);
    if (!process) {
        Log(L"desktop: cannot reach the icon view's process (%lu)", GetLastError());
        return std::nullopt;
    }
    auto* buffer = static_cast<LVHITTESTINFO*>(VirtualAllocEx(process, nullptr, sizeof(LVHITTESTINFO), MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
    if (!buffer) {
        Log(L"desktop: cannot lay the hit test out in Explorer (%lu)", GetLastError());
        CloseHandle(process);
        return std::nullopt;
    }
    LVHITTESTINFO hit{};
    hit.pt = client;
    const BOOL written = WriteProcessMemory(process, buffer, &hit, sizeof(hit), nullptr);
    DWORD_PTR result = 0;
    LRESULT sent = 0;
    if (written)
        sent = SendMessageTimeoutW(list, kListViewHitTest, 0, reinterpret_cast<LPARAM>(buffer), SMTO_ABORTIFHUNG, 400, &result);
    BOOL read = FALSE;
    if (sent)
        read = ReadProcessMemory(process, buffer, &hit, sizeof(hit), nullptr);
    VirtualFreeEx(process, buffer, 0, MEM_RELEASE);
    CloseHandle(process);
    if (!written || !sent || !read) {
        Log(L"desktop: the icon view did not answer the hit test");
        return std::nullopt;
    }
    return hit.iItem >= 0;
}

void ToggleDesktopIcons()
{
    const HWND view = CachedDefView();
    if (!view) {
        Log(L"desktop: no icon view to toggle (Explorer is not running?)");
        return;
    }
    const bool before = DesktopIconsHidden();
    if (!PostMessageW(view, WM_COMMAND, kToggleDesktopIcons, 0)) {
        Log(L"desktop: show/hide icons could not be asked for (%lu)", GetLastError());
        return;
    }
    // Explorer writes HideIcons as it carries the command out: a moment's wait makes the log say what
    // happened rather than what was asked for.
    bool after = before;
    for (DWORD waited = 0; waited < kSettleMs && after == before; waited += kSettleStepMs) {
        Sleep(kSettleStepMs);
        after = DesktopIconsHidden();
    }
    if (after == before)
        Log(L"desktop: icons still %s after the toggle", before ? L"hidden" : L"shown");
    else
        Log(L"desktop: icons %s", after ? L"hidden" : L"shown");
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
    const HWND view = CachedDefView();
    const HWND at = WindowFromPoint(screen);
    // The view itself, or its list (SysListView32): the desktop, not a window in front of it.
    if (!view || !at || (at != view && GetParent(at) != view)) {
        waiting_ = false; // a window in front of it: its own clicks, not the desktop's
        return false;
    }
    const ULONGLONG now = GetTickCount64();
    const int slack = std::max(GetSystemMetrics(SM_CXDOUBLECLK), GetSystemMetrics(SM_CYDOUBLECLK));
    const bool second = waiting_ && now - lastTick_ <= ULONGLONG(GetDoubleClickTime()) &&
                        std::abs(screen.x - last_.x) <= slack && std::abs(screen.y - last_.y) <= slack;
    if (!second) {
        waiting_ = true;
        last_ = screen;
        lastTick_ = now;
        return false;
    }
    waiting_ = false; // a third click counts from the beginning again
    if (g_toggleRunning || now - g_lastToggle.load(std::memory_order_relaxed) < kMinToggleGapMs)
        return false; // the click after a toggle: the desktop is being redrawn, not clicked again
    g_lastToggle = now;
    std::thread(ToggleIfEmpty, screen).detach();
    return true;
}

} // namespace atrium
