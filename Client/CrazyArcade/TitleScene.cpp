#include "TitleScene.h"
#include "AudioManager.h"

void TitleScene::OnEnter()
{
    Audio::PlayMusic("Login.wav");
    LoginScene::OnEnter();
}
