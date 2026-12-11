#ifndef UDP_SOCKET_HPP
#define UDP_SOCKET_HPP

#include <optional>
#include <cstdint>
#include <string>
#include <vector>
#include <span>

namespace network {

struct UDPEndpoint {
    std::string address;
    std::uint16_t port{0};
};

class UDPSocket {
public:
    UDPSocket();
    ~UDPSocket();

    UDPSocket(const UDPSocket&) = delete;
    UDPSocket& operator=(const UDPSocket&) = delete;

    UDPSocket(UDPSocket&& other) noexcept;
    UDPSocket& operator=(UDPSocket&& other) noexcept;

    void bind(const std::string& address, std::uint16_t port);

    [[nodiscard]]
    std::optional<std::vector<std::uint8_t>> receive(UDPEndpoint& sender);

    [[nodiscard]]
    bool send(std::span<const std::uint8_t> data, const UDPEndpoint& destination) const;

    [[nodiscard]]
    int native_handle() const noexcept;

    [[nodiscard]]
    bool is_open() const noexcept;

    [[nodiscard]]
    UDPEndpoint local_endpoint() const;

private:
    int socket_fd;

    void close() noexcept;
};

}

#endif