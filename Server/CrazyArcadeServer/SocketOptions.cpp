#include "SocketOptions.h"
#include <WS2tcpip.h>
#include <mstcpip.h>

namespace {
    bool SetInt(SOCKET sock, int level, int name, DWORD value)
    {
        return setsockopt(sock, level, name, reinterpret_cast<const char*>(&value),
                          sizeof(value)) == 0;
    }
}

namespace SocketOptions {

Result EnableDeadPeerDetection(SOCKET sock)
{
    Result r;

    // keepalive: Windows 10 1709 이상은 소켓 옵션으로 초 단위 지정
    BOOL on = TRUE;
    bool ok = setsockopt(sock, SOL_SOCKET, SO_KEEPALIVE,
                         reinterpret_cast<const char*>(&on), sizeof(on)) == 0;
    ok = ok && SetInt(sock, IPPROTO_TCP, TCP_KEEPIDLE,  kKeepAliveIdleSec)
            && SetInt(sock, IPPROTO_TCP, TCP_KEEPINTVL, kKeepAliveIntervalSec)
            && SetInt(sock, IPPROTO_TCP, TCP_KEEPCNT,   kKeepAliveProbeCount);

    if (!ok) {
        // 옛 Windows: 횟수는 OS 고정(10번)이라 약 15초 걸린다
        tcp_keepalive ka{};
        ka.onoff             = 1;
        ka.keepalivetime     = kKeepAliveIdleSec * 1000;
        ka.keepaliveinterval = kKeepAliveIntervalSec * 1000;
        DWORD bytes = 0;
        ok = WSAIoctl(sock, SIO_KEEPALIVE_VALS, &ka, sizeof(ka), nullptr, 0,
                      &bytes, nullptr, nullptr) == 0;
        r.usedFallback = ok;
    }
    r.keepAlive = ok;

    // 보낸 데이터에 ACK가 없으면 kMaxRetransmitSec초 뒤 포기 (기본값은 약 20초 이상)
    r.maxRetrans = SetInt(sock, IPPROTO_TCP, TCP_MAXRT, kMaxRetransmitSec);
    return r;
}

bool IsPeerLost(int err)
{
    return err == WSAETIMEDOUT || err == WSAENETRESET || err == WSAEHOSTUNREACH
        || err == WSAENETUNREACH;
}

}
