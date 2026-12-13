// A small modal prompt opened from a Launchpad app's context menu: press or
// type a chord (e.g. Ctrl+Alt+W), then Bind / Clear Shortcut / Cancel.
#pragma once

#include <windows.h>

#include <optional>
#include <string>

namespace atrium {

// nullopt: cancelled. An empty string: remove the app's binding. Otherwise a
// canonical chord label already checked with ParseHotkey (shell/app_hotkeys.h).
std::optional<std::wstring> AskAppHotkey(HWND owner, const std::wstring& appName, const std::wstring& current);

} // namespace atrium
