Crazy Arcade Online v0.1
네트워크 게임 프로그래밍 텀프로젝트 (김형민, 김동연, 민규동)

[폴더]
  Server\CrazyArcadeServer.exe   서버
  Client\CrazyArcade.exe         클라이언트 (fmod.dll, Resource 폴더와 함께 두어야 한다)
  별도 런타임 설치 없이 Windows 10/11 x64에서 바로 실행된다.

[실행 순서]
  1. 서버 PC에서 Server\CrazyArcadeServer.exe 실행
       인자 없이 실행하면 0.0.0.0:9000 (같은 LAN의 다른 PC가 접속 가능)
       처음 실행할 때 Windows 방화벽 창이 뜨면 "허용"을 누른다
       한 PC에서만 시험할 때: CrazyArcadeServer.exe 9000 127.0.0.1
  2. 각 PC에서 Client\CrazyArcade.exe 실행
       닉네임과 서버 IP(서버 PC의 IPv4 주소, 한 PC면 127.0.0.1)를 넣고 접속
  3. 로비에서 방을 만들거나 들어간 뒤, 모두 레디하면 방장이 시작 (2~4명)

  집 등 서로 다른 네트워크에서 할 때는 서버 PC 공유기에서 TCP 9000 포트포워딩이 필요하다.
  전적은 서버 폴더의 records.txt에 저장된다.

[조작]
  이동            방향키 또는 WASD
  물풍선          Space 또는 Enter
  채팅            로비·방 화면의 채팅 칸 (한글 입력 가능)
  결과 화면       Enter 또는 클릭 (10초 뒤 자동으로 방으로 돌아감)
  소리            F10 / F11 볼륨 -/+ , F12 음소거

[사용한 라이브러리]
  Made with FMOD Studio by Firelight Technologies Pty Ltd. (FMOD Engine 2.03.15, fmod.dll)
