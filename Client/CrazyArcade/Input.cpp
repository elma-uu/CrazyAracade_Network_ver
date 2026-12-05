#include "Input.h"
#include <imm.h>
#pragma comment(lib, "imm32.lib")

HWND Input::sHwnd = nullptr;
KeyState Input::sKeys[256] = {};
bool Input::sLatched[256] = {};
POINT Input::sMousePos = {};
std::wstring Input::sPendingText;
std::wstring Input::sTypedText;
std::wstring Input::sCompositionText;
bool Input::sTextInputEnabled = false;

namespace {
    std::wstring ReadImeString(HIMC context, DWORD kind)
    {
        const LONG bytes = ImmGetCompositionStringW(context, kind, nullptr, 0);
        if (bytes <= 0) return {};
        std::wstring text(bytes / sizeof(wchar_t), L'\0');
        const LONG read = ImmGetCompositionStringW(context, kind, text.data(), bytes);
        if (read <= 0) return {};
        text.resize(read / sizeof(wchar_t));
        return text;
    }

    void NotifyIme(HWND hwnd, DWORD action)
    {
        const HIMC context = ImmGetContext(hwnd);
        if (!context) return;
        ImmNotifyIME(context, NI_COMPOSITIONSTR, action, 0);
        ImmReleaseContext(hwnd, context);
    }
}

void Input::Initialize(HWND hwnd)
{
    sHwnd = hwnd;
    Clear();
}

void Input::OnKeyMessage(WPARAM vk)
{
    if (vk < 256) sLatched[vk] = true;
}

void Input::Clear()
{
    for (int vk = 0; vk < 256; ++vk) {
        sKeys[vk] = KeyState::None;
        sLatched[vk] = false;
    }
    sPendingText.clear();
    sTypedText.clear();
    sCompositionText.clear();
}

void Input::OnCharMessage(wchar_t ch)
{
    if (!sCompositionText.empty()) {
        if (ch == L'\b') return;
        if (ch == L'\r' || ch == L'\t') NotifyIme(sHwnd, CPS_COMPLETE);
    }
    sPendingText.push_back(ch);
}

void Input::OnImeComposition(LPARAM flags)
{
    if (!sTextInputEnabled) return;
    if (!flags || (flags & GCS_RESULTSTR)) sCompositionText.clear();
    if (!(flags & (GCS_RESULTSTR | GCS_COMPSTR))) return;

    const HIMC context = ImmGetContext(sHwnd);
    if (!context) return;
    if (flags & GCS_RESULTSTR) sPendingText += ReadImeString(context, GCS_RESULTSTR);
    if (flags & GCS_COMPSTR) sCompositionText = ReadImeString(context, GCS_COMPSTR);
    ImmReleaseContext(sHwnd, context);
}

void Input::OnImeEndComposition()
{
    sCompositionText.clear();
}

void Input::CompleteComposition()
{
    if (!sCompositionText.empty()) NotifyIme(sHwnd, CPS_COMPLETE);
    sTypedText += sPendingText;
    sPendingText.clear();
}

void Input::SetTextInputEnabled(bool enabled)
{
    if (!sHwnd) return;
    sTextInputEnabled = enabled;
    if (!enabled && !sCompositionText.empty()) NotifyIme(sHwnd, CPS_CANCEL);
    if (enabled) ImmAssociateContextEx(sHwnd, nullptr, IACE_DEFAULT);   // 창 기본 IME 다시 연결
    else         ImmAssociateContext(sHwnd, nullptr);                  // IME 끄기
    sPendingText.clear();
    sCompositionText.clear();
}

void Input::Update()
{
    const bool focused = GetForegroundWindow() == sHwnd;

    for (int vk = 1; vk < 256; ++vk) {
        bool down = focused && ((GetAsyncKeyState(vk) & 0x8000) || sLatched[vk]);
        sLatched[vk] = false;

        KeyState& state = sKeys[vk];
        bool wasDown = state == KeyState::Down || state == KeyState::Pressed;
        if (down) state = wasDown ? KeyState::Pressed : KeyState::Down;
        else      state = wasDown ? KeyState::Up : KeyState::None;
    }

    POINT pos;
    if (GetCursorPos(&pos) && ScreenToClient(sHwnd, &pos)) sMousePos = pos;

    sTypedText.swap(sPendingText);
    sPendingText.clear();
}

bool Input::IsMouseInClient()
{
    RECT rc;
    GetClientRect(sHwnd, &rc);
    return PtInRect(&rc, sMousePos) != FALSE;
}
