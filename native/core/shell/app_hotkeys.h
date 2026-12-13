// The chords that open apps from the Launchpad (launchpadHotkeys), after the shelf hotkeys that came
// before them: a lone key is only F1-F24 (anything else would eat typing), Alt+F4 stays Windows's, and
// a chord is its modifiers plus such a key. Read on the keyboard hook's thread, which only looks the
// chord up; the app is started on the UI thread that hook posts to, so a slow start never holds a key
// back. The bindings are the settings' "id=chord" strings, an app by its catalog id.
#pragma once

#include "shell/app_catalog.h"

#include <windows.h>

#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace atrium {

// Alt, Ctrl, Shift and Win, one bit each: what a chord holds, and what is held now.
inline constexpr unsigned kHotAlt = 0x1;
inline constexpr unsigned kHotCtrl = 0x2;
inline constexpr unsigned kHotShift = 0x4;
inline constexpr unsigned kHotWin = 0x8;

struct Hotkey {
    unsigned modifiers = 0;
    unsigned vk = 0;
    bool operator==(const Hotkey&) const = default;
};

// "F1" | "Ctrl+Alt+1" | "Ctrl + Shift + F2" (a full-width + too). False for what Atrium will not
// take: a bare key that is not F1-F24, Alt+F4, a modifier written twice, a key it does not know.
bool ParseHotkey(std::wstring_view text, Hotkey& out);
// "Ctrl+Alt+F1": the chord as the settings app writes it.
std::wstring HotkeyLabel(const Hotkey& hotkey);
// The modifiers down now, as Hotkey::modifiers reads (cheap: for the hook thread).
unsigned HotkeyModifiersDown();

class AppHotkeys {
public:
    // id -> the app it names. Launchpad holds more than the catalog does (a folder of the user's own
    // shortcuts, a place Windows draws itself), so the caller resolves the id: the catalog, the system
    // tools, or a file on disk (called on the UI thread).
    using Resolver = std::function<std::optional<CatalogApp>(std::wstring_view id)>;

    // The settings' entries, each an "id=chord". An entry whose id names no app, or whose chord Atrium
    // does not take, is dropped and returned: an app that went keeps no key. One chord once: the last
    // entry written for it wins.
    std::vector<std::wstring> Set(const std::vector<std::wstring>& entries, const Resolver& resolve);
    bool Empty() const;
    size_t Count() const; // the chords that found their app
    // The app this key completes while `held` modifiers are down. For the hook thread: it copies the
    // app out and touches nothing else.
    bool Match(DWORD vk, unsigned held, CatalogApp& app) const;

private:
    struct Binding {
        Hotkey hotkey;
        CatalogApp app;
    };
    mutable std::mutex mu_;
    std::vector<Binding> bindings_;
};

} // namespace atrium
