// Local-only checks for hostname and numeric IPv4 client connections.
// No external DNS or network access is required.

#include "../src/engine/network/TcpTransport.h"

#include <cassert>
#include <cstdio>

using SK::Net::TcpTransport;

static void CloseTestSocket(sk_socket_t socket) {
#ifdef _WIN32
    closesocket(socket);
#else
    close(socket);
#endif
}

static void AcceptTestConnection(sk_socket_t listener) {
    sk_socket_t connection = accept(listener, nullptr, nullptr);
    assert(connection != INVALID_SOCKET);
    CloseTestSocket(connection);
}

static sk_socket_t MakeLoopbackListener(uint16_t& port) {
    sk_socket_t listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    assert(listener != INVALID_SOCKET);

    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    address.sin_port = 0;
    assert(bind(listener, reinterpret_cast<const sockaddr*>(&address), sizeof(address)) == 0);
    assert(listen(listener, 1) == 0);

#ifdef _WIN32
    int length = sizeof(address);
#else
    socklen_t length = sizeof(address);
#endif
    assert(getsockname(listener, reinterpret_cast<sockaddr*>(&address), &length) == 0);
    port = ntohs(address.sin_port);
    assert(port != 0);
    return listener;
}

int main() {
#ifdef _WIN32
    WSADATA wsa;
    assert(WSAStartup(MAKEWORD(2, 2), &wsa) == 0);
#endif

    uint16_t port = 0;
    sk_socket_t listener = MakeLoopbackListener(port);

    {
        TcpTransport client;
        assert(client.ConnectTo("localhost", port));
        assert(client.IsClient());
        AcceptTestConnection(listener);
    }
    {
        TcpTransport client;
        assert(client.ConnectTo("127.0.0.1", port));
        assert(client.IsClient());
        AcceptTestConnection(listener);
    }
    {
        TcpTransport client;
        assert(!client.ConnectTo("", port));
        assert(!client.IsClient());
    }

    CloseTestSocket(listener);
    // TcpTransport owns process-lifetime Winsock initialization; process exit
    // performs the final cleanup after all client objects have been destroyed.
    printf("tcp transport hostname and numeric IPv4 ok\n");
    return 0;
}
