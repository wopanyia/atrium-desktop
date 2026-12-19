// The desktop's icons, shown or hidden by a double click on its empty space (desktopDoubleClickIcons),
// the way the desktop's own View menu does it: the shell's command 0x7402 to the view under
// SHELLDLL_DefView, and the state read back from HideIcons so the two never drift apart. The clicks
// come from the keyboard hook's mouse watcher — one hook for the whole of Atrium — which says only
// where a button went down and must answer at once; whether that was empty desktop is a hit test on the
// view, and the double click is counted here, so a click on an icon and the click after it stay two
// ordinary clicks.
//
// Both the hit test and the toggle talk to Explorer, which is another process: they run on a thread of
// their own, never on the UI thread. The hit test asks the view's own list for the item under the
// point; LVM_ messages are above WM_USER, so Windows does not marshal their struct across processes —
// the LVHITTESTINFO is laid out inside Explorer (VirtualAllocEx) and the message carries that address,
// or Explorer reads a pointer into Atrium's address space and goes down with it.
#pragma once

#include <windows.h>

#include <optional>

namespace atrium {

// Whether the desktop's icons are hidden now (HKCU\...\Explorer\Advanced, HideIcons).
bool DesktopIconsHidden();

// The shell's own show/hide desktop icons, as View > Show desktop icons does it (0x7402 to the view
// that hangs under SHELLDLL_DefView, wherever Explorer has put it this session). Posted, not sent: a
// busy Explorer never holds the caller.
void ToggleDesktopIcons();

// The desktop's icons' list view (SysListView32), or nullptr when Explorer has none to be had.
HWND DesktopIconView();

// Whether an icon sits under `screen` on the desktop's view: true, false, or nothing when the view
// could not be asked (no Explorer, no access to it) — the caller then leaves the desktop alone.
std::optional<bool> DesktopPointHoldsIcon(POINT screen);

// The screen point a mouse watcher's message carries in its lParam (MAKELPARAM(x, y), signed: a display
// left of or above the primary has negative coordinates).
inline POINT ScreenPointFromLParam(LPARAM l)
{
    return POINT{static_cast<LONG>(static_cast<SHORT>(LOWORD(l))), static_cast<LONG>(static_cast<SHORT>(HIWORD(l)))};
}

class DesktopDoubleClick {
public:
    // on: buttons are posted to `sink` as `message` (wParam: WM_LBUTTONDOWN and the rest; lParam:
    // MAKELPARAM(x, y), read with GET_X_LPARAM); off: the watcher goes, and half a double click with it.
    void Set(bool on, HWND sink, UINT message);

    // A left button went down at `screen`: true when that was the second click of a double click on
    // empty desktop. The toggle itself is started on a worker thread and lands a moment later, so this
    // returns at once — it is called from the UI thread, which must not wait for another process.
    bool OnClick(POINT screen);

private:
    int token_ = 0;
    bool waiting_ = false;
    POINT last_{};
    ULONGLONG lastTick_ = 0;
};

} // namespace atrium
