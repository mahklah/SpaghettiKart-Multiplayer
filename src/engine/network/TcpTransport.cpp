#include "TcpTransport.h"

#include <spdlog/spdlog.h>

#include <chrono>
#include <thread>

#ifdef _WIN32
#include <ws2tcpip.h>
#pragma comment(lib, "ws2_32.lib")
#else
#include <cerrno>
#include <cstring>
#include <netdb.h>
#endif

namespace SK::Net {

namespace {

#ifdef _WIN32
// Process-lifetime Winsock initialization.
struct WinsockInit {
    WinsockInit() {
        WSADATA wsa;
        WSAStartup(MAKEWORD(2, 2), &wsa);
    }
    ~WinsockInit() {
        WSACleanup();
    }
};
#endif

void CloseSocket(sk_socket_t s) {
    if (s != INVALID_SOCKET) {
#ifdef _WIN32
        closesocket(s);
#else
        close(s);
#endif
    }
}

void MakeNonBlocking(sk_socket_t s) {
#ifdef _WIN32
    u_long mode = 1;
    ioctlsocket(s, FIONBIO, &mode);
#else
    fcntl(s, F_SETFL, O_NONBLOCK);
#endif
}

void SetNoDelay(sk_socket_t s) {
    int one = 1;
    setsockopt(s, IPPROTO_TCP, TCP_NODELAY, (const char*) &one, sizeof(one));
}

bool ResolveIPv4Addresses(const std::string& host, uint16_t port, std::vector<sockaddr_in>& addresses) {
    addresses.clear();
    if (host.empty()) {
        return false;
    }

    // Numeric IPv4 input stays on the direct path and avoids a DNS lookup.
    sockaddr_in numeric{};
#ifdef _WIN32
    const int parsed = InetPtonA(AF_INET, host.c_str(), &numeric.sin_addr);
#else
    const int parsed = inet_pton(AF_INET, host.c_str(), &numeric.sin_addr);
#endif
    if (parsed == 1) {
        numeric.sin_family = AF_INET;
        numeric.sin_port = htons(port);
        addresses.push_back(numeric);
        return true;
    }

    addrinfo hints{};
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    addrinfo* result = nullptr;
    if (getaddrinfo(host.c_str(), nullptr, &hints, &result) != 0) {
        SPDLOG_WARN("[Net] Could not resolve host: {}", host);
        return false;
    }
    for (addrinfo* current = result; current != nullptr; current = current->ai_next) {
        if (current->ai_family != AF_INET || current->ai_addrlen < sizeof(sockaddr_in)) {
            continue;
        }
        sockaddr_in address = *reinterpret_cast<const sockaddr_in*>(current->ai_addr);
        address.sin_port = htons(port);
        addresses.push_back(address);
    }
    if (result != nullptr) {
        freeaddrinfo(result);
    }
    return !addresses.empty();
}

bool SetNonBlockingConnect(sk_socket_t sock, const sockaddr_in& address, int timeoutMs) {
    if (connect(sock, reinterpret_cast<const sockaddr*>(&address), sizeof(address)) == 0) {
        return true;
    }
#ifdef _WIN32
    if (WSAGetLastError() != WSAEWOULDBLOCK) {
        return false;
    }
#else
    if (errno != EINPROGRESS) {
        return false;
    }
#endif
    fd_set wfds;
    FD_ZERO(&wfds);
    FD_SET(sock, &wfds);
    timeval tv{ timeoutMs / 1000, (timeoutMs % 1000) * 1000 };
    if (select((int) sock + 1, nullptr, &wfds, nullptr, &tv) <= 0) {
        return false;
    }
    int err = 0;
    socklen_t len = sizeof(err);
    getsockopt(sock, SOL_SOCKET, SO_ERROR, (char*) &err, &len);
    return err == 0;
}

} // namespace

TcpTransport::~TcpTransport() {
    Disconnect();
}

bool TcpTransport::StartHost(uint16_t port) {
#ifdef _WIN32
    static WinsockInit wsaInit;
#endif
    if (mRunning.load()) {
        return false;
    }
    mListenSock = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (mListenSock == INVALID_SOCKET) {
        return false;
    }
    int one = 1;
    setsockopt(mListenSock, SOL_SOCKET, SO_REUSEADDR, (const char*) &one, sizeof(one));

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    addr.sin_port = htons(port);
    if (bind(mListenSock, (sockaddr*) &addr, sizeof(addr)) != 0) {
        mError = "bind failed";
        CloseSocket(mListenSock);
        mListenSock = INVALID_SOCKET;
        return false;
    }
    if (listen(mListenSock, 8) != 0) {
        mError = "listen failed";
        CloseSocket(mListenSock);
        mListenSock = INVALID_SOCKET;
        return false;
    }
    MakeNonBlocking(mListenSock);

    mHosting.store(true);
    mRunning.store(true);
    mThread = std::thread(&TcpTransport::IoLoop, this);
    SPDLOG_INFO("[Net] Hosting on port {}", port);
    return true;
}

bool TcpTransport::ConnectTo(const std::string& ip, uint16_t port) {
#ifdef _WIN32
    static WinsockInit wsaInit;
#endif
    if (mRunning.load()) {
        return false;
    }

    std::vector<sockaddr_in> addresses;
    if (!ResolveIPv4Addresses(ip, port, addresses)) {
        mError = "host resolution failed";
        return false;
    }

    for (const sockaddr_in& address : addresses) {
        sk_socket_t sock = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (sock == INVALID_SOCKET) {
            continue;
        }
        MakeNonBlocking(sock);
        if (!SetNonBlockingConnect(sock, address, 2000)) {
            CloseSocket(sock);
            continue;
        }
        SetNoDelay(sock);

        {
            std::lock_guard<std::mutex> lock(mMutex);
            Peer p;
            p.sock = sock;
            mPeers[0] = std::move(p);
        }
        mClientPeer.store(0);
        mRunning.store(true);
        mThread = std::thread(&TcpTransport::IoLoop, this);
        SPDLOG_INFO("[Net] Connected to {}:{}", ip, port);
        return true;
    }

    mError = "connect failed";
    return false;
}

bool TcpTransport::DisconnectFlushed(int timeoutMs) {
    if (!mRunning.load()) {
        return true; // nothing was ever connected
    }
    // Wait for the IO thread to drain every peer's sendBuf. The loop body only
    // needs mMutex, which IoLoop holds per select() window, so this cannot
    // deadlock with it; the deadline is what keeps a stalled peer from hanging
    // the game thread (a dead link's send buffer simply never empties).
    // steady_clock's tick is signed (int64); keep the arithmetic in it so the
    // comparison below is not a signed/unsigned mismatch.
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);
    while (mRunning.load()) {
        bool pending = false;
        {
            std::lock_guard<std::mutex> lock(mMutex);
            for (auto& [id, peer] : mPeers) {
                if (!peer.sendBuf.empty()) {
                    pending = true;
                    break;
                }
            }
        }
        if (!pending) {
            break;
        }
        if (std::chrono::steady_clock::now() > deadline) {
            SPDLOG_WARN("[Net] flush timeout after {} ms: closing with bytes still queued", timeoutMs);
            return false;
        }
        std::this_thread::yield();
    }
    Disconnect();
    return true;
}

void TcpTransport::Disconnect() {
    if (!mRunning.exchange(false)) {
        return;
    }
    if (mThread.joinable()) {
        mThread.join();
    }
    std::lock_guard<std::mutex> lock(mMutex);
    CloseSocket(mListenSock);
    mListenSock = INVALID_SOCKET;
    for (auto& [id, peer] : mPeers) {
        CloseSocket(peer.sock);
    }
    mPeers.clear();
    mHosting.store(false);
    mClientPeer.store(-1);
    mEvents.clear();
}

void TcpTransport::SendTo(int peer, const std::vector<uint8_t>& bytes) {
    std::lock_guard<std::mutex> lock(mMutex);
    auto it = mPeers.find(peer);
    if (it == mPeers.end()) {
        return;
    }
    // Cap backlog; if this ever trips the link is dead and recv will say so.
    if (it->second.sendBuf.size() > (1u << 20)) {
        return;
    }
    it->second.sendBuf.insert(it->second.sendBuf.end(), bytes.begin(), bytes.end());
}

void TcpTransport::Broadcast(const std::vector<uint8_t>& bytes, int exceptPeer) {
    std::lock_guard<std::mutex> lock(mMutex);
    for (auto& [id, peer] : mPeers) {
        if (id == exceptPeer || peer.sock == INVALID_SOCKET) {
            continue;
        }
        peer.sendBuf.insert(peer.sendBuf.end(), bytes.begin(), bytes.end());
    }
}

bool TcpTransport::Poll(std::deque<NetEvent>& out) {
    std::lock_guard<std::mutex> lock(mMutex);
    if (mEvents.empty()) {
        return false;
    }
    out.insert(out.end(), std::make_move_iterator(mEvents.begin()), std::make_move_iterator(mEvents.end()));
    mEvents.clear();
    return true;
}

size_t TcpTransport::PeerCount() const {
    std::lock_guard<std::mutex> lock(mMutex);
    return mPeers.size();
}

void TcpTransport::QueueEvent(NetEvent ev) {
    std::lock_guard<std::mutex> lock(mMutex);
    // Keep at most one queued disconnect per peer.
    if (ev.kind == NetEvent::Kind::PeerDisconnected) {
        for (auto& e : mEvents) {
            if (e.kind == NetEvent::Kind::PeerDisconnected && e.peer == ev.peer) {
                return;
            }
        }
    }
    mEvents.push_back(std::move(ev));
}

void TcpTransport::ClosePeerLocked(int peer) {
    auto it = mPeers.find(peer);
    if (it == mPeers.end()) {
        return;
    }
    CloseSocket(it->second.sock);
    mPeers.erase(it);
}

void TcpTransport::IoLoop() {
    uint8_t rbuf[4096];
    while (mRunning.load()) {
        std::vector<int> peerIds;
        std::vector<int> wantWrite;
        sk_socket_t listenSock;
        {
            std::lock_guard<std::mutex> lock(mMutex);
            listenSock = mListenSock;
            for (auto& [id, peer] : mPeers) {
                peerIds.push_back(id);
                if (!peer.sendBuf.empty()) {
                    wantWrite.push_back(id);
                }
            }
        }

        fd_set rfds, wfds;
        FD_ZERO(&rfds);
        FD_ZERO(&wfds);
        // Windows ignores select()'s first argument and SOCKET doesn't fit an
        // int, so track the max in the native socket type and cast once.
        sk_socket_t maxFd = 0;
        if (listenSock != INVALID_SOCKET) {
            FD_SET(listenSock, &rfds);
            maxFd = listenSock > maxFd ? listenSock : maxFd;
        }
        std::map<sk_socket_t, int> fdToPeer; // socket handle -> peer id
        {
            std::lock_guard<std::mutex> lock(mMutex);
            for (int id : peerIds) {
                sk_socket_t s = mPeers[id].sock;
                if (s == INVALID_SOCKET) {
                    continue;
                }
                FD_SET(s, &rfds);
                fdToPeer[s] = id;
                maxFd = s > maxFd ? s : maxFd;
            }
            for (int id : wantWrite) {
                auto it = mPeers.find(id);
                if (it != mPeers.end() && it->second.sock != INVALID_SOCKET) {
                    FD_SET(it->second.sock, &wfds);
                    maxFd = it->second.sock > maxFd ? it->second.sock : maxFd;
                }
            }
        }

        timeval tv{ 0, 10 * 1000 };
        int ready = select((int) (maxFd + 1), &rfds, &wfds, nullptr, &tv);
        if (ready < 0) {
            break; // socket error or Windows interrupted; tear down via mRunning
        }

        // --- accept new peers (host) ---
        if (listenSock != INVALID_SOCKET && FD_ISSET(listenSock, &rfds)) {
            for (;;) {
                sk_socket_t s = accept(listenSock, nullptr, nullptr);
                if (s == INVALID_SOCKET) {
                    break;
                }
                SetNoDelay(s);
                MakeNonBlocking(s);
                int id = mNextPeerId++;
                {
                    std::lock_guard<std::mutex> lock(mMutex);
                    Peer p;
                    p.sock = s;
                    mPeers[id] = std::move(p);
                }
                NetEvent ev;
                ev.kind = NetEvent::Kind::PeerConnected;
                ev.peer = id;
                QueueEvent(std::move(ev));
            }
        }

        if (ready == 0) {
            continue;
        }

        // --- reads ---
        std::vector<int> deadPeers;
        for (auto& [sock, id] : fdToPeer) {
            if (!FD_ISSET(sock, &rfds)) {
                continue;
            }
            int n = recv(sock, (char*) rbuf, sizeof(rbuf), 0);
            if (n > 0) {
                // Parse complete frames under the lock, queue events.
                std::lock_guard<std::mutex> lock(mMutex);
                auto it = mPeers.find(id);
                if (it == mPeers.end()) {
                    continue;
                }
                it->second.recvBuf.insert(it->second.recvBuf.end(), rbuf, rbuf + n);
                std::vector<uint8_t>& buf = it->second.recvBuf;
                size_t off = 0;
                bool bad = false;
                while (buf.size() - off >= kHeaderSize) {
                    FrameHeader fh;
                    if (!ParseHeader(buf.data() + off, buf.size() - off, fh) || fh.len > 0xFFFF) {
                        bad = true;
                        break;
                    }
                    if (buf.size() - off - kHeaderSize < fh.len) {
                        break; // incomplete
                    }
                    NetEvent ev;
                    ev.kind = NetEvent::Kind::Packet;
                    ev.peer = id;
                    ev.type = fh.type;
                    ev.payload.assign(buf.begin() + off + kHeaderSize,
                                      buf.begin() + off + kHeaderSize + fh.len);
                    mEvents.push_back(std::move(ev));
                    off += kHeaderSize + fh.len;
                }
                if (bad) {
                    deadPeers.push_back(id);
                } else {
                    buf.erase(buf.begin(), buf.begin() + off);
                }
            } else {
                // n == 0: peer closed. n < 0 on Linux w/o EWOULDBLOCK: also drop.
                deadPeers.push_back(id);
            }
        }

        // --- writes ---
        for (int id : wantWrite) {
            std::lock_guard<std::mutex> lock(mMutex);
            auto it = mPeers.find(id);
            if (it == mPeers.end() || it->second.sock == INVALID_SOCKET) {
                continue;
            }
            if (!FD_ISSET(it->second.sock, &wfds)) {
                continue;
            }
            Peer& peer = it->second;
            if (peer.sendBuf.empty()) {
                continue;
            }
            int len = peer.sendBuf.size() > 65536 ? 65536 : (int) peer.sendBuf.size();
            int sent = send(peer.sock, (const char*) peer.sendBuf.data(), len, 0);
            if (sent > 0) {
                peer.sendBuf.erase(peer.sendBuf.begin(), peer.sendBuf.begin() + sent);
            } else if (sent < 0) {
#ifdef _WIN32
                int err = WSAGetLastError();
                if (err != WSAEWOULDBLOCK) {
                    deadPeers.push_back(id);
                }
#else
                if (errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR) {
                    deadPeers.push_back(id);
                }
#endif
            }
        }

        // --- report dead peers once (outside the per-iteration lock scope) ---
        for (int id : deadPeers) {
            bool isClientPeer = (mClientPeer.load() == id);
            {
                std::lock_guard<std::mutex> lock(mMutex);
                ClosePeerLocked(id);
            }
            if (isClientPeer) {
                mClientPeer.store(-1);
            }
            NetEvent ev;
            ev.kind = NetEvent::Kind::PeerDisconnected;
            ev.peer = id;
            QueueEvent(std::move(ev));
        }
    }
}

} // namespace SK::Net
