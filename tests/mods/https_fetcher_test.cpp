// HttpsFetcher (libcurl, D12) against a tiny HTTP server on 127.0.0.1 inside the test: size caps, status codes,
// redirect limits and protocols, the low-speed timeout, and that the game's settings never talk plain HTTP or fall
// back from TLS. No network beyond the loopback interface; the server binds 127.0.0.1 only (no firewall prompt).
#include <atomic>
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <cstdint>
#include <format>
#include <map>
#include <string>
#include <thread>
#include <vector>

#include "oa4/mods/index_client.hpp"

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
using Socket = SOCKET;
constexpr Socket kNoSocket = INVALID_SOCKET;
inline void close_socket(Socket s) {
    closesocket(s);
}
inline int poll_socket(pollfd* fds, unsigned n, int timeout_ms) {
    return WSAPoll(fds, n, timeout_ms);
}
using IoLen = int;
constexpr int kSendFlags = 0;
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>
using Socket = int;
constexpr Socket kNoSocket = -1;
inline void close_socket(Socket s) {
    close(s);
}
inline int poll_socket(pollfd* fds, unsigned n, int timeout_ms) {
    return poll(fds, n, timeout_ms);
}
using IoLen = std::size_t;
constexpr int kSendFlags = MSG_NOSIGNAL;  // the client may have hung up (size cap, timeout): no SIGPIPE
#endif

using namespace oa4::mods;

namespace {

struct Reply {
    std::string head;  // status line + headers, without the empty line
    std::string body;
    int stall_ms = 0;  // wait after the headers (slow server)
};

// Serves fixed replies by request path, one connection at a time, until destroyed.
class LoopbackServer {
public:
    explicit LoopbackServer(std::map<std::string, Reply> routes) : routes_(std::move(routes)) {
#ifdef _WIN32
        WSADATA wsa{};
        REQUIRE(WSAStartup(MAKEWORD(2, 2), &wsa) == 0);
#endif
        listener_ = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        REQUIRE(listener_ != kNoSocket);
        sockaddr_in addr{};
        addr.sin_family = AF_INET;
        addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        addr.sin_port = 0;
        REQUIRE(bind(listener_, reinterpret_cast<sockaddr*>(&addr), sizeof addr) == 0);
        REQUIRE(listen(listener_, 8) == 0);
        socklen_t len = sizeof addr;
        REQUIRE(getsockname(listener_, reinterpret_cast<sockaddr*>(&addr), &len) == 0);
        port_ = ntohs(addr.sin_port);
        thread_ = std::thread([this] { serve(); });
    }
    LoopbackServer(const LoopbackServer&) = delete;
    LoopbackServer& operator=(const LoopbackServer&) = delete;
    LoopbackServer(LoopbackServer&&) = delete;
    LoopbackServer& operator=(LoopbackServer&&) = delete;
    ~LoopbackServer() {
        stop_ = true;
        thread_.join();
        close_socket(listener_);
#ifdef _WIN32
        WSACleanup();
#endif
    }

    [[nodiscard]] std::string url(std::string_view path, std::string_view scheme = "http") const {
        return std::format("{}://127.0.0.1:{}{}", scheme, port_, path);
    }
    [[nodiscard]] int requests() const { return requests_.load(); }

private:
    void serve() {
        while (!stop_) {
            pollfd p{};
            p.fd = listener_;
            p.events = POLLIN;
            if (poll_socket(&p, 1, 50) <= 0) {
                continue;
            }
            const Socket client = accept(listener_, nullptr, nullptr);
            if (client == kNoSocket) {
                continue;
            }
            ++requests_;
            answer(client);
            close_socket(client);
        }
    }

    void answer(Socket client) {
        std::string request;
        char buffer[2048];
        while (request.find("\r\n\r\n") == std::string::npos && request.size() < 16384) {
            const auto n = recv(client, buffer, static_cast<IoLen>(sizeof buffer), 0);
            if (n <= 0) {
                return;
            }
            request.append(buffer, static_cast<std::size_t>(n));
            if (!request.starts_with("GET ")) {
                break;  // not HTTP (a TLS ClientHello): answer at once
            }
        }
        // "GET /path HTTP/1.1"; anything else (a TLS ClientHello) gets a plain HTTP answer that TLS cannot parse.
        std::string path = "/";
        if (request.starts_with("GET ")) {
            path = request.substr(4, request.find(' ', 4) - 4);
        }
        const auto it = routes_.find(path);
        const Reply reply = it != routes_.end() ? it->second : Reply{.head = "HTTP/1.1 404 Not Found", .body = "no"};
        const std::string head =
            std::format("{}\r\nContent-Length: {}\r\nConnection: close\r\n\r\n", reply.head, reply.body.size());
        send_all(client, head);
        for (int waited = 0; waited < reply.stall_ms && !stop_; waited += 20) {
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
        }
        send_all(client, reply.body);
    }

    static void send_all(Socket s, std::string_view data) {
        while (!data.empty()) {
            const auto n = send(s, data.data(), static_cast<IoLen>(data.size()), kSendFlags);
            if (n <= 0) {
                return;
            }
            data.remove_prefix(static_cast<std::size_t>(n));
        }
    }

    std::map<std::string, Reply> routes_;
    Socket listener_ = kNoSocket;
    int port_ = 0;
    std::atomic<bool> stop_{false};
    std::atomic<int> requests_{0};
    std::thread thread_;
};

// Fast limits for the tests; plain http to the loopback server only.
HttpOptions test_options() {
    return {.connect_timeout_s = 5,
            .low_speed_bytes = 1,
            .low_speed_time_s = 1,
            .total_timeout_s = 20,
            .max_redirects = 5,
            .allow_loopback_http = true};
}

std::optional<std::string> get(Fetcher& f, const std::string& url, std::uint64_t max, std::string& out) {
    out.clear();
    return f.fetch(url, max, [&](std::span<const std::uint8_t> chunk) {
        out.append(reinterpret_cast<const char*>(chunk.data()), chunk.size());
        return true;
    });
}

}  // namespace

TEST_CASE("HttpsFetcher: limits, status and redirects against a loopback server", "[mods][index][https]") {
    const std::string big(100'000, 'x');
    LoopbackServer server({
        {"/ok", {.head = "HTTP/1.1 200 OK", .body = "hello"}},
        {"/big", {.head = "HTTP/1.1 200 OK", .body = big}},
        {"/moved", {.head = "HTTP/1.1 302 Found\r\nLocation: /ok", .body = ""}},
        {"/loop", {.head = "HTTP/1.1 302 Found\r\nLocation: /loop", .body = ""}},
        {"/ftp", {.head = "HTTP/1.1 302 Found\r\nLocation: ftp://127.0.0.1/x", .body = ""}},
        {"/gone", {.head = "HTTP/1.1 410 Gone", .body = "gone"}},
        {"/slow", {.head = "HTTP/1.1 200 OK", .body = "late", .stall_ms = 4000}},
    });
    HttpsFetcher fetcher(test_options());
    std::string body;

    CHECK_FALSE(get(fetcher, server.url("/ok"), 100, body).has_value());
    CHECK(body == "hello");
    // Size cap: the Content-Length alone stops the transfer, and so does the counted body.
    const auto too_big = get(fetcher, server.url("/big"), 1000, body);
    REQUIRE(too_big.has_value());
    CHECK(too_big->find("more than 1000 bytes") != std::string::npos);
    CHECK(body.size() <= 1000);
    CHECK_FALSE(get(fetcher, server.url("/big"), big.size(), body).has_value());
    CHECK(body.size() == big.size());
    // Redirects: followed within the same protocol, at most 5, never to another protocol.
    CHECK_FALSE(get(fetcher, server.url("/moved"), 100, body).has_value());
    CHECK(body == "hello");
    CHECK(get(fetcher, server.url("/loop"), 100, body).has_value());
    CHECK(get(fetcher, server.url("/ftp"), 100, body).has_value());
    // Only 200 counts; the error body is not delivered.
    const auto gone = get(fetcher, server.url("/gone"), 100, body);
    REQUIRE(gone.has_value());
    CHECK(body.empty());
    // A server that stalls is cut off by the low-speed limit.
    const auto start = std::chrono::steady_clock::now();
    CHECK(get(fetcher, server.url("/slow"), 100, body).has_value());
    CHECK(std::chrono::steady_clock::now() - start < std::chrono::seconds(4));
}

TEST_CASE("HttpsFetcher: the game's settings use TLS only", "[mods][index][https][security]") {
    LoopbackServer server({{"/ok", {.head = "HTTP/1.1 200 OK", .body = "hello"}}});
    HttpsFetcher game;  // default options, as in the game
    std::string body;
    // Plain http is refused before any connection, also to the loopback interface.
    const auto plain = get(game, server.url("/ok"), 100, body);
    REQUIRE(plain.has_value());
    CHECK(plain->find("https://") != std::string::npos);
    CHECK(server.requests() == 0);
    // https:// to a server that does not speak TLS: the handshake fails, there is no fallback to plain HTTP.
    HttpOptions quick;
    quick.connect_timeout_s = 5;
    quick.low_speed_time_s = 2;
    quick.total_timeout_s = 10;
    HttpsFetcher tls(quick);
    CHECK(get(tls, server.url("/ok", "https"), 100, body).has_value());
    CHECK(body.empty());
    // Test options allow plain http only to 127.0.0.1.
    HttpsFetcher test(test_options());
    CHECK(get(test, "http://example.org/x", 100, body).has_value());
    CHECK(get(test, "ftp://127.0.0.1/x", 100, body).has_value());
}
