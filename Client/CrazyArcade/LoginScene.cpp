#include "LoginScene.h"
#include "SceneManager.h"
#include "Input.h"
#include "Gfx.h"
#include "NetworkManager.h"
#include "GameClient.h"
#include "AudioManager.h"
#include "Game.h"

namespace {
    // Back_Login.bmp의 800×600 좌표
    constexpr RECT kPanel{ 249, 402, 551, 544 };
    constexpr RECT kStartButton{ 146, 416, 234, 530 };
    constexpr RECT kExitButton{ 565, 416, 655, 530 };
    constexpr RECT kLocalButton{ 315, 559, 482, 591 };
    constexpr RECT kLocalLabel{ 321, 562, 476, 586 };
    constexpr RECT kFields[]{ { 331, 438, 535, 465 }, { 331, 473, 535, 500 } };
    constexpr const wchar_t* kLabels[]{ L"닉네임", L"서버 IP" };
    constexpr COLORREF kPanelColor = RGB(18, 38, 63);
    constexpr COLORREF kErrorColor = RGB(255, 154, 144);

    constexpr int kMaxNameBytes = MAX_NAME_LEN - 1;   // UTF-8 기준, '\0' 자리 제외
    constexpr size_t kMaxIpChars = 15;                // "255.255.255.255"
    constexpr ULONGLONG kLoginTimeoutMs = 5000;       // 로그인 응답 대기 시간

    void Fill(HDC hdc, const RECT& rect, COLORREF color)
    {
        HBRUSH brush = CreateSolidBrush(color);
        FillRect(hdc, &rect, brush);
        DeleteObject(brush);
    }

    int Utf8Bytes(const std::wstring& text)
    {
        if (text.empty()) return 0;
        return WideCharToMultiByte(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr);
    }
}

void LoginScene::OnEnter()
{
    Input::SetTextInputEnabled(true);
    // 전에 입력한 값이 있으면 다시 채워 준다
    mName = GameClient::MyName();
    mIp = GameClient::ServerIp();
}

void LoginScene::OnExit()
{
    Input::SetTextInputEnabled(false);
}

void LoginScene::Update(float)
{
    const bool clicked = Input::GetKeyDown(VK_LBUTTON) && Input::IsMouseInClient();
    const POINT mouse = Ui::ToCanvas(Input::GetMousePosition());
    if (clicked && PtInRect(&kExitButton, mouse)) {
        Game::Quit();
        return;
    }

    if (Input::GetKeyDown(VK_ESCAPE) && (mConnectPending || mConnected)) {
        NetworkManager::Disconnect();
        GameClient::ResetLogin();
        mConnectPending = false;
        mConnected = false;
        mMessage.clear();
        return;
    }
    // 기존 2인 모드
    if (Input::GetKeyDown(VK_F9) || (clicked && PtInRect(&kLocalButton, mouse))) {
        NetworkManager::Disconnect();
        GameClient::ResetLogin();
        Audio::PlayMusic("Menu.wav");
        SceneManager::ChangeScene(SceneType::Select);
        return;
    }
    // 로비 미리보기
    if (Input::GetKeyDown(VK_F8)) {
        NetworkManager::Disconnect();
        GameClient::ResetLogin();
        GameClient::StartLobbyPreview();
        Audio::PlayMusic("Menu.wav");
        SceneManager::ChangeScene(SceneType::Lobby);
        return;
    }

    if (mConnectPending) {
        ConnectToServer();
        return;
    }
    if (mConnected) {
        UpdateLoginWait();
        if (mConnected) return;   // 로그인 응답을 기다리는 동안은 입력을 막는다
    }

    if (clicked) {
        if (PtInRect(&kStartButton, mouse) || PtInRect(&kFields[1 - mFocus], mouse))
            Input::CompleteComposition();
    }
    HandleTyping();
    if (clicked && !mConnectPending) HandleClick(mouse);
}

void LoginScene::HandleClick(POINT mouse)
{
    if (PtInRect(&kStartButton, mouse)) {
        Submit();
        return;
    }
    for (int field = 0; field < FieldCount; ++field) {
        if (PtInRect(&kFields[field], mouse)) mFocus = field;
    }
}

void LoginScene::HandleTyping()
{
    for (wchar_t ch : Input::GetTypedText()) {
        switch (ch) {
        case L'\r': Submit(); return;
        case L'\t': mFocus = (mFocus + 1) % FieldCount; break;
        case L'\b': {
            std::wstring& text = (mFocus == FieldName) ? mName : mIp;
            if (!text.empty()) text.pop_back();
            break;
        }
        default:
            TypeChar(ch);
            break;
        }
    }
}

void LoginScene::TypeChar(wchar_t ch)
{
    if (ch < 0x20 || ch == 0x7F) return;   // 나머지 제어 문자

    if (mFocus == FieldIp) {
        if (((ch >= L'0' && ch <= L'9') || ch == L'.') && mIp.size() < kMaxIpChars)
            mIp.push_back(ch);
        return;
    }

    mMessageColor = kErrorColor;
    // 전적 파일이 공백으로 나뉘어서 공백은 막는다
    if (ch == L' ') {
        mMessage = L"닉네임에는 공백을 쓸 수 없습니다";
        return;
    }
    // 이모지는 받지 않는다
    if (ch >= 0xD800 && ch <= 0xDFFF) return;

    if (Utf8Bytes(mName + ch) > kMaxNameBytes) {
        mMessage = L"닉네임은 한글 5자, 영문·숫자 15자까지입니다";
        return;
    }
    mName.push_back(ch);
    mMessage.clear();
}

void LoginScene::Submit()
{
    mMessageColor = kErrorColor;
    if (mName.empty()) {
        mFocus = FieldName;
        mMessage = L"닉네임을 입력하세요";
        return;
    }
    if (mIp.empty()) {
        mFocus = FieldIp;
        mMessage = L"서버 IP를 입력하세요";
        return;
    }
    mMessage = L"서버에 접속하는 중...";
    mMessageColor = RGB(255, 255, 255);
    mConnectPending = true;
}

void LoginScene::ConnectToServer()
{
    mConnectPending = false;
    mMessageColor = kErrorColor;

    std::string ip;   // 숫자와 점만 입력받으므로 ASCII 그대로 옮긴다
    for (wchar_t ch : mIp) ip.push_back(static_cast<char>(ch));
    if (!NetworkManager::Connect(ip.c_str(), SERVER_PORT)) {
        mMessage = L"접속 실패: " + NetworkManager::LastError();
        return;
    }

    GameClient::SetLoginInfo(mName, mIp);
    GameClient::RequestLogin();
    mConnected = true;
    mMessage = L"로그인하는 중...";
    mMessageColor = RGB(255, 255, 255);
}

void LoginScene::UpdateLoginWait()
{
    auto fail = [this](const std::wstring& message) {
        NetworkManager::Disconnect();
        GameClient::ResetLogin();
        mConnected = false;
        mMessage = message;
        mMessageColor = kErrorColor;
    };

    if (!NetworkManager::IsConnected()) {   // 로그인 응답 전에 끊김
        fail(L"연결 끊김: " + NetworkManager::LastError());
        return;
    }

    switch (GameClient::GetLoginState()) {
    case GameClient::LoginState::LoggedIn:
        Audio::PlayMusic("Menu.wav");
        SceneManager::ChangeScene(SceneType::Lobby);
        break;
    case GameClient::LoginState::Failed:
        // 서버가 막는 건 중복 닉네임뿐이다
        mFocus = FieldName;
        fail(L"로그인 실패: 이미 접속 중인 닉네임입니다");
        break;
    case GameClient::LoginState::Waiting:
        if (GetTickCount64() - GameClient::LoginRequestedAt() > kLoginTimeoutMs)
            fail(L"로그인 실패: 서버가 응답하지 않습니다");
        break;
    default:
        break;
    }
}

void LoginScene::Render(HDC hdc)
{
    HDC canvas = mCanvas.Begin(hdc);
    Gfx::DrawOpaque(canvas, BitmapID::Login, 0, 0, Ui::CanvasW, Ui::CanvasH, 0, 0, Ui::CanvasW, Ui::CanvasH);

    Fill(canvas, kPanel, kPanelColor);
    Gfx::DrawPixelText(canvas, { 260, 406, 540, 433 }, L"온라인 로그인", Ui::Yellow, Gfx::Align::Center, 18);

    const bool caretOn = !mConnected && !mConnectPending && (GetTickCount64() / 500) % 2 == 0;
    for (int field = 0; field < FieldCount; ++field) {
        const RECT& box = kFields[field];
        Gfx::DrawPixelText(canvas, { 263, box.top, box.left - 5, box.bottom }, kLabels[field],
            Ui::Dim, Gfx::Align::Left, 14);
        Fill(canvas, box, RGB(8, 23, 43));
        Gfx::DrawRoundFrame(canvas, box, 3, field == mFocus ? Ui::Yellow : RGB(65, 103, 143), 1);
        std::wstring text = (field == FieldName) ? mName : mIp;
        if (field == FieldName && field == mFocus) text += Input::CompositionText();
        if (field == mFocus && caretOn) text += L"│";
        Gfx::DrawPixelText(canvas, { box.left + 8, box.top, box.right - 8, box.bottom },
            text, Ui::White, Gfx::Align::Left, 14);
    }

    if (mMessage.empty()) {
        Gfx::DrawPixelText(canvas, { 258, 510, 542, 533 }, L"Tab 칸 이동 · Enter 접속", Ui::Dim);
    } else {
        const int split = Gfx::PixelTextFit(mMessage, 274);
        Gfx::DrawPixelText(canvas, { 258, 503, 542, 520 }, mMessage.substr(0, split), mMessageColor);
        Gfx::DrawPixelText(canvas, { 258, 521, 542, 538 }, mMessage.substr(split), mMessageColor);
    }

    Fill(canvas, kLocalLabel, RGB(255, 177, 34));
    Gfx::DrawPixelText(canvas, kLocalLabel, L"2인 모드 (F9)", RGB(52, 28, 4),
        Gfx::Align::Center, 16, kPanelColor, 0);
    Gfx::DrawPixelText(canvas, { 20, 560, 193, 590 }, L"F8 로비 미리보기", Ui::White, Gfx::Align::Left, 13);
    mCanvas.Present(hdc);
}
