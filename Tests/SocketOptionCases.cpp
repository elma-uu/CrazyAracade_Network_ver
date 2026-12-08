// 12/8 B-01: accept한 소켓에 끊김 감지 옵션(keepalive·TCP_MAXRT)이 실제로 걸리는지 확인
// 루프백으로 연결 하나를 만들고, 서버 쪽 소켓에 EnableDeadPeerDetection을 부른 뒤 getsockopt로 다시 읽는다.
// (전원·랜선을 뽑는 상황 자체는 루프백으로 만들 수 없어서 2대 PC 수동 테스트로 확인)
// 빌드:
//   cl /nologo /utf-8 /EHsc /std:c++17 Tests\SocketOptionCases.cpp Server\CrazyArcadeServer\SocketOptions.cpp ws2_32.lib
//   SocketOptionCases.exe
#include "../Server/CrazyArcadeServer/SocketOptions.h"
#include <WS2tcpip.h>
#include <cstdio>

using namespace SocketOptions;

static int failed = 0;
static void check(const char* id, bool passed)
{
    printf("%s %s\n", id, passed ? "PASS" : "FAIL");
    if (!passed) failed++;
}

static DWORD GetInt(SOCKET s, int level, int name)
{
    DWORD v = 0xFFFFFFFF;
    int len = sizeof(v);
    if (getsockopt(s, level, name, reinterpret_cast<char*>(&v), &len) != 0) return 0xFFFFFFFF;
    return v;
}

int main()
{
    WSADATA wsa;
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) { printf("WSAStartup failed\n"); return 1; }

    SOCKET listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = 0;                                   // 빈 포트 아무거나
    inet_pton(AF_INET, "127.0.0.1", &addr.sin_addr);
    bind(listener, reinterpret_cast<sockaddr*>(&addr), sizeof(addr));
    listen(listener, 1);
    int alen = sizeof(addr);
    getsockname(listener, reinterpret_cast<sockaddr*>(&addr), &alen);

    SOCKET client = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    bool connected = connect(client, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) == 0;
    SOCKET server = accept(listener, nullptr, nullptr);
    check("SOCK-00 loopback connect/accept", connected && server != INVALID_SOCKET);

    // 서버처럼 논블로킹으로 바꾼 뒤 옵션을 건다
    u_long noblock = 1;
    ioctlsocket(server, FIONBIO, &noblock);
    const Result r = EnableDeadPeerDetection(server);

    check("SOCK-01 keepalive enabled", r.keepAlive && GetInt(server, SOL_SOCKET, SO_KEEPALIVE) != 0);
    if (!r.usedFallback) {
        check("SOCK-02 keepalive idle 5s",     GetInt(server, IPPROTO_TCP, TCP_KEEPIDLE)  == kKeepAliveIdleSec);
        check("SOCK-03 keepalive interval 1s", GetInt(server, IPPROTO_TCP, TCP_KEEPINTVL) == kKeepAliveIntervalSec);
        check("SOCK-04 keepalive probes 5",    GetInt(server, IPPROTO_TCP, TCP_KEEPCNT)   == kKeepAliveProbeCount);
    } else {
        printf("SOCK-02..04 SKIP (old Windows: SIO_KEEPALIVE_VALS fallback)\n");
    }
    check("SOCK-05 TCP_MAXRT 10s", r.maxRetrans && GetInt(server, IPPROTO_TCP, TCP_MAXRT) == kMaxRetransmitSec);
    check("SOCK-06 detection time <= 15s",
          kKeepAliveIdleSec + kKeepAliveIntervalSec * kKeepAliveProbeCount <= 15 && kMaxRetransmitSec <= 15);

    // 옵션을 걸어도 평소 송수신은 그대로
    const char msg[] = "ping";
    send(client, msg, sizeof(msg), 0);
    char buf[16] = {};
    int got = 0;
    for (int i = 0; i < 100 && got <= 0; ++i) { got = recv(server, buf, sizeof(buf), 0); if (got <= 0) Sleep(10); }
    check("SOCK-07 normal recv still works", got == sizeof(msg));

    // 끊긴 이유 분류: 응답 없이 사라짐 vs RST vs 정상 WOULDBLOCK
    check("SOCK-08 WSAETIMEDOUT/WSAENETRESET = peer lost", IsPeerLost(WSAETIMEDOUT) && IsPeerLost(WSAENETRESET));
    check("SOCK-09 WOULDBLOCK/RESET are not peer lost",   !IsPeerLost(WSAEWOULDBLOCK) && !IsPeerLost(WSAECONNRESET));

    closesocket(client);
    closesocket(server);
    closesocket(listener);
    WSACleanup();

    printf(failed == 0 ? "ALL PASS\n" : "FAILED: %d\n", failed);
    return failed;
}
