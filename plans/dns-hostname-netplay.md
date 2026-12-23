# Plan: DNS hostname support for netplay client connections

## Goal
Allow the existing client to join with either a numeric IPv4 address or a DNS hostname, preserving current connection behavior, timeout handling, and error reporting. Done when hostname resolution works cross-platform, numeric IPv4 still works, invalid input fails cleanly, and the available build/self-check and a local resolution check pass.

## Decisions
- Reuse the existing TCP connection path rather than adding a new protocol or service.
- Use the platform address resolver for IPv4 hostnames and numeric addresses.
- Preserve the existing two-second connect timeout; do not silently turn DNS lookup into a background service or add matchmaking.
- Resolve through `getaddrinfo()` with IPv4 results, then attempt each resolved address in order.
- Keep the change small and test the resolver/connection behavior without external network dependencies.

## Key findings
- [`TcpTransport.cpp`](../src/engine/network/TcpTransport.cpp:57) previously parsed only numeric IPv4 using `InetPtonA`/`inet_pton`.
- [`TcpTransport::ConnectTo()`](../src/engine/network/TcpTransport.cpp:171) now resolves IPv4 hostnames and tries each resolved address with a fresh socket, retaining the existing 2000 ms connection timeout and cleanup.
- [`TcpTransport.h`](../src/engine/network/TcpTransport.h:22) already includes the Windows socket headers; POSIX networking headers are included there too, with `<netdb.h>` added for `getaddrinfo()` declarations.
- [`build_check.bat`](../build_check.bat:20) builds the game and runs protocol self-checks. [`tests/tcp_transport_selfcheck.cpp`](../tests/tcp_transport_selfcheck.cpp:1) adds a loopback-only transport check. The script links the existing static `spdlog`, `fmt`, and Windows socket libraries, so no ignored local stub is required.

## Tasks
- [x] 1. Added cross-platform IPv4 hostname resolution and address iteration in the existing TCP connection path.
- [x] 2. Preserved numeric IPv4 behavior and added resolution/connection failure logging.
- [x] 3. Added a small runnable resolver self-check that uses only a loopback listener and does not require an external DNS server or public network.
- [x] 4. Ran [`build_check.bat`](../build_check.bat) successfully twice, including the installed-library transport test: the game build, all protocol self-checks, and the loopback hostname/numeric IPv4 test passed (`BUILD+SELFCHECK OK`). The loopback listener accepts each connection before the next test, avoiding a backlog-only false failure.
- [x] 5. Reviewed the diff and left the change uncommitted; the pre-existing [`libultraship/`](../libultraship) modification was not included.

## Next step
The DNS hostname feature is implemented and verified locally. A real external DNS name and non-Windows platform remain suitable for later runtime testing.

## Open questions / blockers
- DNS lookup can block independently of the existing connect timeout; if local testing shows a UI stall, address that separately rather than hiding it with an arbitrary timeout.
