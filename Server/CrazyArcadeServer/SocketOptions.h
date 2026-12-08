#pragma once
#include <WinSock2.h>

// 12/8 B-01: 전원·랜선이 갑자기 끊긴 클라이언트(FIN/RST가 오지 않는 half-open 연결)를
// 서버가 스스로 알아채도록 accept한 소켓에 거는 옵션.
//  - 아무것도 주고받지 않을 때(로비·대기실): TCP keepalive
//      kKeepAliveIdleSec 동안 조용하면 kKeepAliveIntervalSec 간격으로 probe,
//      kKeepAliveProbeCount번 응답이 없으면 연결 종료 (약 10초)
//  - 보낼 데이터가 있는데 ACK가 안 올 때(게임 중): TCP_MAXRT
//      재전송을 kMaxRetransmitSec초까지만 하고 연결 종료
// 끊긴 소켓은 recv/send가 WSAETIMEDOUT·WSAENETRESET을 돌려주고,
// SESSION이 "connection lost"로 닫아 기존 끊김 처리(방 퇴장·알림)를 그대로 탄다.
namespace SocketOptions {
    constexpr DWORD kKeepAliveIdleSec     = 5;
    constexpr DWORD kKeepAliveIntervalSec = 1;
    constexpr DWORD kKeepAliveProbeCount  = 5;
    constexpr DWORD kMaxRetransmitSec     = 10;

    // 각 옵션이 실제로 걸렸는지 (테스트·로그용)
    struct Result {
        bool keepAlive   = false;   // SO_KEEPALIVE + 시간 설정
        bool maxRetrans  = false;   // TCP_MAXRT
        bool usedFallback = false;  // TCP_KEEPIDLE 등이 없는 옛 Windows → SIO_KEEPALIVE_VALS 사용
    };

    Result EnableDeadPeerDetection(SOCKET sock);

    // 상대가 응답 없이 사라졌을 때 오는 에러 (keepalive 실패·재전송 시간 초과)
    bool IsPeerLost(int err);
}
