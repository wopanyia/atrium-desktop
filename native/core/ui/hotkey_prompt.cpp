#include "ui/hotkey_prompt.h"

#include "localization.h"
#include "shell/app_hotkeys.h"

#include <algorithm>
#include <cwctype>

namespace atrium {

namespace {

constexpr wchar_t kClass[] = L"AtriumAppHotkeyPrompt";
constexpr int kIdHint = 101, kIdEdit = 102, kIdBind = 103, kIdClear = 104, kIdCancel = 105;
constexpr int kWidth = 440, kHeight = 196;

struct State {
    HWND hint = nullptr;
    HWND edit = nullptr;
    std::wstring appName;
    std::wstring current;
    std::optional<std::wstring> result;
    bool done = false;
};

LRESULT CALLBACK Proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam)
{
    State* state = reinterpret_cast<State*>(GetWindowLongPtrW(window, GWLP_USERDATA));
    switch (message) {
    case WM_CREATE: {
        auto* create = reinterpret_cast<CREATESTRUCTW*>(lparam);
        state = static_cast<State*>(create->lpCreateParams);
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(state));
        HFONT font = reinterpret_cast<HFONT>(GetStockObject(DEFAULT_GUI_FONT));
        auto control = [&](const wchar_t* className, const wchar_t* text, DWORD style, int id, int x, int y, int w, int h) {
            HWND made = CreateWindowExW(0, className, text, WS_CHILD | WS_VISIBLE | style, x, y, w, h, window,
                                        reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), GetModuleHandleW(nullptr), nullptr);
            if (made)
                SendMessageW(made, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
            return made;
        };
        state->hint = control(L"Static", L"", 0, kIdHint, 16, 14, kWidth - 32, 44);
        state->edit = control(L"Edit", L"", WS_BORDER | ES_AUTOHSCROLL, kIdEdit, 16, 66, kWidth - 32, 26);
        control(L"Button", Tr(L"Bind"), BS_DEFPUSHBUTTON, kIdBind, kWidth - 254, 110, 76, 28);
        control(L"Button", Tr(L"Clear Shortcut"), BS_PUSHBUTTON, kIdClear, kWidth - 170, 110, 92, 28);
        control(L"Button", Tr(L"Cancel"), BS_PUSHBUTTON, kIdCancel, kWidth - 92, 110, 76, 28);
        SetWindowTextW(state->hint,
                       TrFormat(L"Shortcut for “%s”. Press a chord (Ctrl+Alt+W) or type it; F1-F24 work alone.",
                                state->appName.c_str())
                           .c_str());
        SetWindowTextW(state->edit, state->current.c_str());
        SetFocus(state->edit);
        return 0;
    }
    case WM_COMMAND:
        if (!state)
            break;
        switch (LOWORD(wparam)) {
        case kIdBind: {
            wchar_t text[128]{};
            GetWindowTextW(state->edit, text, 128);
            Hotkey hotkey{};
            if (!ParseHotkey(text, hotkey)) {
                SetWindowTextW(state->hint,
                               Tr(L"Invalid shortcut. Use a modifier with a letter or digit, or F1-F24 alone."));
                return 0;
            }
            state->result = HotkeyLabel(hotkey);
            state->done = true;
            DestroyWindow(window);
            return 0;
        }
        case kIdClear:
            state->result = std::wstring{};
            state->done = true;
            DestroyWindow(window);
            return 0;
        case kIdCancel:
        case IDCANCEL:
            state->done = true;
            DestroyWindow(window);
            return 0;
        default:
            break;
        }
        break;
    case WM_CLOSE:
        if (state)
            state->done = true;
        DestroyWindow(window);
        return 0;
    default:
        break;
    }
    return DefWindowProcW(window, message, wparam, lparam);
}

} // namespace

std::optional<std::wstring> AskAppHotkey(HWND owner, const std::wstring& appName, const std::wstring& current)
{
    static const bool registered = [] {
        WNDCLASSW wc{};
        wc.lpfnWndProc = Proc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.hbrBackground = GetSysColorBrush(COLOR_WINDOW);
        wc.lpszClassName = kClass;
        return RegisterClassW(&wc) != 0;
    }();
    if (!registered)
        return std::nullopt;

    State state;
    state.appName = appName;
    state.current = current;

    RECT work{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    const int x = (work.left + work.right - kWidth) / 2;
    const int y = (work.top + work.bottom - kHeight) / 2;
    HWND window = CreateWindowExW(WS_EX_TOPMOST | WS_EX_DLGMODALFRAME | WS_EX_CONTROLPARENT, kClass,
                                  Tr(L"Keyboard Shortcut"), WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_VISIBLE,
                                  x, y, kWidth, kHeight, owner, nullptr, GetModuleHandleW(nullptr), &state);
    if (!window)
        return std::nullopt;
    ShowWindow(window, SW_SHOWNORMAL);
    SetForegroundWindow(window);

    MSG msg{};
    while (!state.done && GetMessageW(&msg, nullptr, 0, 0) > 0) {
        // Capture a real chord while the prompt is up: the edit box keeps the
        // focus, so the key message would otherwise go to it as plain text.
        if ((msg.message == WM_KEYDOWN || msg.message == WM_SYSKEYDOWN) && msg.hwnd &&
            (msg.hwnd == window || IsChild(window, msg.hwnd)) && state.edit) {
            const unsigned vk = static_cast<unsigned>(msg.wParam);
            const bool word = (vk >= L'A' && vk <= L'Z') || (vk >= L'0' && vk <= L'9') || (vk >= VK_F1 && vk <= VK_F24);
            const unsigned held = HotkeyModifiersDown();
            const bool function = vk >= VK_F1 && vk <= VK_F24;
            if (word && (held != 0 || function) && !(held == kHotAlt && vk == VK_F4)) {
                SetWindowTextW(state.edit, HotkeyLabel(Hotkey{held, vk}).c_str());
                continue;
            }
        }
        if (IsDialogMessageW(window, &msg))
            continue;
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    if (IsWindow(window))
        DestroyWindow(window);
    if (owner && IsWindow(owner))
        SetForegroundWindow(owner);
    return state.result;
}

} // namespace atrium
