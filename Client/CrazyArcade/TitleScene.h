#pragma once
#include "LoginScene.h"

// 타이틀 화면 (12/5 김동연: 타이틀과 로그인을 한 화면으로 합쳤다. 처음 들어올 때 타이틀 음악만 다르다)
class TitleScene : public LoginScene {
public:
    void OnEnter() override;
};
