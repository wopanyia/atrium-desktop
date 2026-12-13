// The desktop's icons, shown or hidden by a double click on its empty space (desktopDoubleClickIcons),
// the way the desktop's own View menu does it: the shell's command 0x7402 to the view under
// SHELLDLL_DefView, and the state read back from HideIcons so the two never drift apart. The clicks
// come from the keyboard hook's mouse watcher — one hook for the whole of Atrium — which says only
// where a button went down; whether that was empty desktop is a hit test on the view, and the double
// click is counted here, so a click on an icon and the click after it stay two ordinary clicks.
#pragma once

#include <windows.h>

namespace atrium {

// Whether the desktop's icons are hidden now (HKCU\...\Explorer\Advanced, HideIcons).
bool DesktopIconsHidden();

// The shell's own show/hide desktop icons, as View > Show desktop icons does it (0x7402 to the view
// that hangs under SHELLDLL_DefView, wherever Explorer has put it this session).
void ToggleDesktopIcons();

// The desktop's icons' list view (SysListView32), or nullptr when Explorer has none to be had.
HWND DesktopIconView();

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
    // empty desktop, which has been toggled by the time this returns.
    bool OnClick(POINT screen);

private:
    int token_ = 0;
    bool waiting_ = false;
    POINT last_{};
    ULONGLONG lastTick_ = 0;
};

} // namespace atrium
