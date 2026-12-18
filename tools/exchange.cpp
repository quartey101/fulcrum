#include <arpa/inet.h>
#include <netinet/tcp.h>
#include <sys/socket.h>
#include <unistd.h>

#include <array>
#include <bit>
#include <cerrno>
#include <charconv>
#include <csignal>
#include <iostream>
#include <system_error>
#include <vector>

#include "fulcrum/sharded.hpp"

namespace {
using namespace fulcrum;

struct Socket {
    int fd;
    explicit Socket(int f) : fd(f) {
        if (fd < 0) throw std::system_error(errno, std::generic_category());
    }
    ~Socket() { close(fd); }
    Socket(const Socket&) = delete;
    Socket& operator=(const Socket&) = delete;
};

unsigned number(std::string_view value, unsigned limit) {
    unsigned result{};
    auto end = value.data() + value.size();
    auto [p, ec] = std::from_chars(value.data(), end, result);
    if (ec != std::errc{} || p != end || result > limit)
        throw std::invalid_argument("bad argument");
    return result;
}

template <std::size_t N>
bool transfer(int fd, std::array<unsigned char, N>& buffer, bool writing) {
    std::size_t n = 0;
    while (n < N) {
        auto* ptr = buffer.data() + n;
        auto k = writing ? send(fd, ptr, N - n, 0) : recv(fd, ptr, N - n, 0);
        if (k < 0 && errno == EINTR) continue;
        if (k <= 0) return false;
        n += static_cast<std::size_t>(k);
    }
    return true;
}

// Network byte order, no native struct layout or unaligned accesses.
void serve(int fd, ShardedExchange& engine, unsigned batch) {
    int yes = 1;
    timeval timeout{30, 0};
    if (setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &yes, sizeof yes) ||
        setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof timeout) ||
        setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof timeout))
        throw std::system_error(errno, std::generic_category());
    std::vector<std::array<unsigned char, 28>> frames(batch);
    std::vector<Request> requests(batch);
    std::vector<Reply> replies(batch);
    for (;;) {
        for (unsigned i = 0; i < batch; ++i) {
            auto& bytes = frames[i];
            if (!transfer(fd, bytes, false)) return;
            if (bytes[0] != 1) return;
            auto get = [&](unsigned index, unsigned width) {
                std::uint64_t value = 0;
                while (width--) value = (value << 8) | bytes[index++];
                return value;
            };
            requests[i] = {
                static_cast<Action>(bytes[1]),         static_cast<std::uint16_t>(get(2, 2)),
                static_cast<std::uint32_t>(get(4, 4)), get(8, 8),
                std::bit_cast<Price>(get(16, 8)),      static_cast<Qty>(get(24, 4))};
        }
        engine.process(requests, replies);
        for (unsigned i = 0; i < batch; ++i) {
            const auto& bytes = frames[i];
            const auto& reply = replies[i];
            std::array<unsigned char, 48> out{};
            std::copy_n(bytes.begin(), 16, out.begin());
            out[1] = static_cast<unsigned char>(reply.status);
            auto put = [&](unsigned end, unsigned width, std::uint64_t v) {
                while (width--) {
                    out[--end] = static_cast<unsigned char>(v);
                    v >>= 8;
                }
            };
            put(20, 4, reply.traded);
            put(24, 4, reply.remaining);
            put(32, 8, std::bit_cast<std::uint64_t>(reply.last));
            put(40, 8, std::bit_cast<std::uint64_t>(reply.bid));
            put(48, 8, std::bit_cast<std::uint64_t>(reply.ask));
            if (!transfer(fd, out, true)) return;
        }
    }
}
}  // namespace

int main(int argc, char** argv) {
    try {
        if (argc > 6)
            throw std::invalid_argument(
                "fulcrum_exchange [port [symbols [connections [workers [batch]]]]]");
        const auto port = argc > 1 ? number(argv[1], 65535) : 0;
        const auto symbols = argc > 2 ? number(argv[2], 64) : 4;
        const auto sessions = argc > 3 ? number(argv[3], 1000000) : 1;
        if (!symbols || !sessions) throw std::invalid_argument("empty exchange");
        const auto workers = argc > 4 ? number(argv[4], symbols) : 1;
        const auto batch = argc > 5 ? number(argv[5], 4096) : 1;
        ShardedExchange engine(symbols, workers, batch);
        std::signal(SIGPIPE, SIG_IGN);
        Socket server(socket(AF_INET, SOCK_STREAM, 0));
        sockaddr_in addr{};
        addr.sin_family = AF_INET;
        addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        addr.sin_port = htons(static_cast<std::uint16_t>(port));
        socklen_t len = sizeof addr;
        auto* raw = reinterpret_cast<sockaddr*>(&addr);
        if (bind(server.fd, raw, len) || listen(server.fd, 8) || getsockname(server.fd, raw, &len))
            throw std::system_error(errno, std::generic_category());
        std::cout << ntohs(addr.sin_port) << std::endl;
        for (unsigned i = 0; i < sessions; ++i) {
            Socket client(accept(server.fd, nullptr, nullptr));
            serve(client.fd, engine, batch);
        }
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
