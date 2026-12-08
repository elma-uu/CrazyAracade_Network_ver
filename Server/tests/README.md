# 서버 테스트 (김형민)

서버를 `127.0.0.1:9000`으로 직접 띄우고, 테스트가 클라이언트 역할을 해서 패킷을 주고받는다.
방화벽 창이 뜨지 않도록 서버는 127.0.0.1에만 열린다. 서버 로그는 `logs/`에 남는다.

## 실행

1. 서버를 Debug x64로 빌드한다 (`Server/x64/Debug/CrazyArcadeServer.exe`).
2. 이 폴더에서 실행한다 (Python 3.11 이상, 추가 패키지 없음).

```bat
python test_basic_flow.py
python test_1126_leave_winner.py
python test_1127_two_rooms.py
python test_1129_full_game.py
python test_1130_records.py
python test_1202_stability.py
python test_1203_logs.py
python test_1204_room_rules.py
python test_1204_client_attack.py
python test_1205_float_move.py
python test_1205_chat.py
python test_1208_apple_tree.py
```

다른 exe로 시험하려면 환경 변수 `CA_SERVER_EXE`에 경로를 넣는다.
결과는 `PASS`/`FAIL` 줄과 마지막 `N/M checks passed`로 나오고, 모두 통과하면 종료 코드 0이다.
서버가 게임 결과를 exe 폴더의 `records.txt`에 쓰므로, 테스트가 끝나면 `net.py`가 그 파일을 테스트 전 상태로 되돌린다.
모든 테스트는 마지막에 서버 로그에 `[check]`(방·세션 기록 불일치, Debug 빌드만)가 없는지도 확인한다.

## 내용

| 파일 | 확인하는 것 |
|---|---|
| `test_basic_flow.py` | 로그인 → 방 → 레디 → 시작 → 게임 중 끊김. `DummyClient`가 빌드돼 있으면 에코 5가지(민규동) |
| `test_1126_leave_winner.py` | 게임 중에 나가면 탈락, 마지막 생존자 승리(`OVER_OTHERS_LEFT`), 방장 이탈, 전원 이탈 |
| `test_1127_two_rooms.py` | 4인 방 2개 동시 진행: 방끼리 패킷이 섞이지 않는지, 끝난 뒤 두 번째 판 |
| `test_1128_records_load.py` | 서버가 시작할 때 exe 폴더의 `records.txt`를 읽는지 (테스트 동안만 파일을 바꾸고 되돌린다) |
| `test_1129_full_game.py` | 메인 루프 3단계(게임 진행): 숲(이동·막힘, 물풍선 피하기, 자기 물풍선에 탈락 → 승리, 두 번째 판), 얼음(하트 3개 → 탈락), 도시(30초 시간 만료 → 무승부, 기차·아이템). 세 방 동시 진행, 약 35초 |
| `test_1130_records.py` | 로그인 전적(파일에 있는 닉네임·처음 보는 닉네임), 판 끝 1승·1패와 `S2C_GameOver`의 받는 사람 전적, 게임 중 이탈 1패, 무승부는 기록 없음, 서버 재시작 후에도 유지. 약 40초 |
| `test_1202_stability.py` | 봇 8명이 방 2개에서 무작위로 움직이고 물풍선을 놓으며 연속으로 판을 한다. 게임 중 끊김·게임 중인 방 입장 거절, 같은 방 같은 결과, 방끼리 안 섞임, 패킷 크기, 전적 파일, 에러·`[check]` 없음, 서버 메모리. 기본 방마다 3판(약 40초), `CA_ROUNDS=20`이면 20판, `CA_SEED`로 같은 무작위 재현 |
| `test_1203_logs.py` | 로그 줄마다 시각, 끊긴 이유(closed by client / connection reset / bad packet), RST는 `[error]`가 아님, 무시한 패킷 2000개 → 로그 10줄 + 건너뛴 줄 수, 그동안에도 다른 클라 응답, 방장 맵 300번 변경도 같은 제한 |
| `test_1204_room_rules.py` | 계획서의 로그인·방 규칙 (Self-Check 근거): 닉네임 중복·빈 이름·공백·16바이트·한글, 없는 방 번호, 정원 4명(`ENTER_FULL`), 방 나가기 → 로비, 시작 조건(아무도/방장만 레디 안 함, 손님 시작, 혼자), 손님 맵 선택 무시, 방장 맵 변경 → 전원 레디 해제, 쓰는 색·7번 색 거절, 33번째 접속 거부 |
| `test_1204_client_attack.py` | 실제 클라 `NetworkManager.cpp`로 만든 프로브(`client_attack_probe.cpp`, 빌드는 테스트가 함)가 서버에 접속해 `SendAttack` → 자기 칸에 물풍선, 다른 사람도 `S2C_Attack`을 받음, 같은 칸 두 번째는 거절. 12/5부터 `SendChat`도: 한글 한 줄이 그대로 돌아옴, 300바이트 줄은 글자 경계에서 잘려 서버가 받아 줌 |
| `test_1205_float_move.py` | 실수 좌표 이동(12/5): 누르는 동안 12ms마다 1/8칸씩 `S2C_Move`, 떼면 칸 사이에 멈추고 더 보내지 않음, 다른 사람도 같은 위치, 물풍선은 몸 가운데에서 가장 가까운 칸(0.25 → 0열, 0.75 → 1열), 블록 앞 1.0에 딱 붙어 멈춤 |
| `test_1205_chat.py` | 채팅(12/5): 로비 채팅은 로비 전원(나 포함), 방 채팅은 그 방만(로비·다른 방에 안 감), 게임 중 채팅은 무시하고 접속 유지, 제어 문자 → 공백·앞뒤 공백 제거, 빈 줄·깨진 UTF-8 버림, `\0` 없는 192바이트 → 191바이트, 3초에 7줄 → 5줄 + 본인에게만 안내 1줄, 3초 뒤 다시 가능, 크기가 틀린 `C2S_Chat`은 끊김 |
| `test_1208_apple_tree.py` | 숲 사과나무(12/8, U-02): 블록을 부수고 (11,1)까지 걸어가 왼쪽 사과나무를 맞히면 왼쪽 물줄기 0, 놓은 사람 사과 1개가 `S2C_StageState`로 방 전원에게, 블록을 부술 때는 0개, 나무는 남아 다시 맞히면 2개, 아무도 안 맞음 |
| `test_1128_recorddb.cpp` | `RecordDB` 단위 테스트 (C++): 없는 파일, 저장·다시 읽기, 틀린 줄, 65535 상한, 저장 실패 시 원본 유지 |
| `net.py` | 공용 도우미 (서버 실행, 패킷 만들기·받기, 로그인·입장·시작, 인게임 패킷 기록기 `Rec`·`setup`, 전적 파일 백업·복원) |
| `run_cpp_test.bat` | C++ 단위 테스트 빌드·실행 (`run_cpp_test.bat test_1128_recorddb`) |

도시에서 기차가 떨어뜨린 시계가 마침 서 있는 칸에 떨어지면(드묾) 무승부 대신 시계를 먹은 사람이 이기는지 확인한다.
