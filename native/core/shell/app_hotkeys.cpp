#include "shell/app_hotkeys.h"

#include <algorithm>
#include <cwctype>
#include <optional>
#include <utility>

namespace atrium {

namespace {

constexpr unsigned kFirstFunctionKey = 0x70; // VK_F1
constexpr unsigned kLastFunctionKey = 0x87;  // VK_F24
constexpr size_t kMaxBindings = 256;         // as many as the settings keep entries

std::wstring_view Trimmed(std::wstring_view text)
{
    auto space = [](wchar_t ch) { return ch == L' ' || ch == L'\t' || ch == L'\r' || ch == L'\n'; };
    while (!text.empty() && space(text.front()))
        text.remove_prefix(1);
    while (!text.empty() && space(text.back()))
        text.remove_suffix(1);
    return text;
}

bool EqualsIgnoringCase(std::wstring_view a, std::wstring_view b)
{
    if (a.size() != b.size())
        return false;
    for (size_t i = 0; i < a.size(); ++i) {
        if (std::towlower(a[i]) != std::towlower(b[i]))
            return false;
    }
    return true;
}

// A letter, a digit, or F1-F24: what may follow a chord's modifiers.
unsigned VirtualKeyOf(std::wstring_view key)
{
    if (key.size() == 1) {
        const wchar_t ch = wchar_t(std::towupper(key.front()));
        if ((ch >= L'A' && ch <= L'Z') || (ch >= L'0' && ch <= L'9'))
            return unsigned(ch);
        return 0;
    }
    if (key.size() < 2 || std::towupper(key.front()) != L'F')
        return 0;
    unsigned number = 0;
    for (size_t i = 1; i < key.size(); ++i) {
        if (key[i] < L'0' || key[i] > L'9')
            return 0;
        number = number * 10 + unsigned(key[i] - L'0');
        if (number > 24)
            return 0;
    }
    return number >= 1 ? 0x6F + number : 0;
}

} // namespace

bool ParseHotkey(std::wstring_view text, Hotkey& out)
{
    const std::wstring_view whole = Trimmed(text);
    if (whole.empty())
        return false;
    std::vector<std::wstring_view> parts;
    size_t start = 0;
    for (size_t i = 0; i <= whole.size(); ++i) {
        if (i == whole.size() || whole[i] == L'+' || whole[i] == L'＋') {
            parts.push_back(Trimmed(whole.substr(start, i - start)));
            start = i + 1;
        }
    }
    const unsigned vk = VirtualKeyOf(parts.back());
    if (vk == 0)
        return false;
    unsigned modifiers = 0;
    for (size_t i = 0; i + 1 < parts.size(); ++i) {
        unsigned bit = 0;
        if (EqualsIgnoringCase(parts[i], L"alt"))
            bit = kHotAlt;
        else if (EqualsIgnoringCase(parts[i], L"ctrl") || EqualsIgnoringCase(parts[i], L"control"))
            bit = kHotCtrl;
        else if (EqualsIgnoringCase(parts[i], L"shift"))
            bit = kHotShift;
        else if (EqualsIgnoringCase(parts[i], L"win") || EqualsIgnoringCase(parts[i], L"cmd") || EqualsIgnoringCase(parts[i], L"super"))
            bit = kHotWin;
        else
            return false;
        if (modifiers & bit)
            return false; // written twice
        modifiers |= bit;
    }
    const bool functionKey = vk >= kFirstFunctionKey && vk <= kLastFunctionKey;
    if (modifiers == 0 && !functionKey)
        return false; // a bare key would eat typing
    if (modifiers == kHotAlt && vk == VK_F4)
        return false; // Windows closes the window in front with that one
    out = Hotkey{modifiers, vk};
    return true;
}

std::wstring HotkeyLabel(const Hotkey& hotkey)
{
    std::wstring label;
    if (hotkey.modifiers & kHotCtrl)
        label += L"Ctrl+";
    if (hotkey.modifiers & kHotAlt)
        label += L"Alt+";
    if (hotkey.modifiers & kHotShift)
        label += L"Shift+";
    if (hotkey.modifiers & kHotWin)
        label += L"Win+";
    if (hotkey.vk >= kFirstFunctionKey && hotkey.vk <= kLastFunctionKey) {
        label += L'F';
        label += std::to_wstring(hotkey.vk - 0x6F);
    } else {
        label += wchar_t(hotkey.vk);
    }
    return label;
}

unsigned HotkeyModifiersDown()
{
    auto down = [](int vk) { return (GetAsyncKeyState(vk) & 0x8000) != 0; };
    unsigned held = 0;
    if (down(VK_MENU))
        held |= kHotAlt;
    if (down(VK_CONTROL))
        held |= kHotCtrl;
    if (down(VK_SHIFT))
        held |= kHotShift;
    if (down(VK_LWIN) || down(VK_RWIN))
        held |= kHotWin;
    return held;
}

std::vector<std::wstring> AppHotkeys::Set(const std::vector<std::wstring>& entries, const Resolver& resolve)
{
    std::vector<Binding> fresh;
    std::vector<std::wstring> dropped;
    for (const std::wstring& entry : entries) {
        if (fresh.size() >= kMaxBindings)
            break;
        const std::wstring_view text(entry);
        const size_t equals = text.find(L'=');
        if (equals == std::wstring_view::npos || equals == 0 || equals + 1 >= text.size()) {
            dropped.push_back(entry);
            continue;
        }
        Hotkey hotkey{};
        if (!ParseHotkey(text.substr(equals + 1), hotkey)) {
            dropped.push_back(entry);
            continue;
        }
        std::optional<CatalogApp> app;
        if (resolve)
            app = resolve(text.substr(0, equals));
        if (!app) {
            dropped.push_back(entry); // nothing on this PC answers to that id any more
            continue;
        }
        std::erase_if(fresh, [&](const Binding& binding) { return binding.hotkey == hotkey; }); // one chord once
        fresh.push_back(Binding{hotkey, std::move(*app)});
    }
    std::lock_guard lock(mu_);
    bindings_ = std::move(fresh);
    return dropped;
}

bool AppHotkeys::Empty() const
{
    std::lock_guard lock(mu_);
    return bindings_.empty();
}

size_t AppHotkeys::Count() const
{
    std::lock_guard lock(mu_);
    return bindings_.size();
}

bool AppHotkeys::Match(DWORD vk, unsigned held, CatalogApp& app) const
{
    std::lock_guard lock(mu_);
    for (const Binding& binding : bindings_) {
        if (binding.hotkey.vk == vk && binding.hotkey.modifiers == held) {
            app = binding.app;
            return true;
        }
    }
    return false;
}

} // namespace atrium
