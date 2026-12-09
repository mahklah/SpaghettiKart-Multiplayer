#pragma once

// Minimal TCP transport for LAN play: one background IO thread owns all
// sockets. The game thread only enqueues bytes and drains parsed events, so
// no game state is ever touched off-thread.
//
// Roles: a host listens and gets one peer id per accepted connection; a client
// has a single peer id (0) pointing at the host. The game layer (NetSession)
// decides who sends what to whom.

#include <atomic>
#include <cstdint>
#include <deque>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "NetProtocol.h"

#ifdef _WIN32
#include <winsock2.h>
using sk_socket_t = SOCKET;
#else
#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>
using sk_socket_t = int;
#define INVALID_SOCKET (-1)
#endif

namespace SK::Net {

struct NetEvent {
    enum class Kind : uint8_t { PeerConnected, PeerDisconnected, Packet };
    Kind kind = Kind::Packet;
    int peer = -1;
    PacketType type{};
    std::vector<uint8_t> payload; // empty unless Packet
};

class TcpTransport {
public:
    TcpTransport() = default;
    ~TcpTransport();

    TcpTransport(const TcpTransport&) = delete;
    TcpTransport& operator=(const TcpTransport&) = delete;

    bool StartHost(uint16_t port);                       // listen on 0.0.0.0
    bool ConnectTo(const std::string& ip, uint16_t port); // client side
    void Disconnect();
    // P4a: flush whatever SendTo/Broadcast queued, then close. Disconnect()
    // alone can drop the last packets: it joins the IO thread and closes the
    // sockets, and a queued Bye sitting in sendBuf at that moment never goes
    // out - the host then only sees the teardown and cannot tell a voluntary
    // Leave from a dropped link. Bounded (a few ms on loopback/LAN); returns
    // false if the deadline passed with bytes still queued.
    bool DisconnectFlushed(int timeoutMs = 200);

    // Game thread only:
    void SendTo(int peer, const std::vector<uint8_t>& bytes);
    void Broadcast(const std::vector<uint8_t>& bytes, int exceptPeer = -1);
    bool Poll(std::deque<NetEvent>& out); // drains; returns true if anything

    bool IsHosting() const { return mHosting.load(); }
    bool IsClient() const { return mClientPeer.load() >= 0; }
    int ClientPeer() const { return mClientPeer.load(); } // -1 when not client
    size_t PeerCount() const;

private:
    struct Peer {
        sk_socket_t sock = INVALID_SOCKET;
        std::vector<uint8_t> recvBuf;
        std::vector<uint8_t> sendBuf;
    };

    void IoLoop();
    void ClosePeerLocked(int peer);
    void QueueEvent(NetEvent ev);

    std::thread mThread;
    std::atomic<bool> mRunning{ false };
    std::atomic<bool> mHosting{ false };
    std::atomic<int> mClientPeer{ -1 };

    sk_socket_t mListenSock = INVALID_SOCKET;

    mutable std::mutex mMutex;
    std::map<int, Peer> mPeers; // key: peer id (client uses id 0)
    int mNextPeerId = 1;        // host-side ids start at 1; client is always 0

    std::deque<NetEvent> mEvents;

    std::string mError;
};

} // namespace SK::Net
