#include "network/UDPSocket.hpp"
#include <system_error>
#include <sys/socket.h>
#include <netinet/in.h>
#include <sys/types.h>
#include <arpa/inet.h>
#include <stdexcept>
#include <unistd.h>
#include <cstring>
#include <utility>
#include <fcntl.h>
#include <cerrno>

namespace network {

namespace {

void throw_socket_error(const char* message) {
    throw std::system_error(
        errno,
        std::generic_category(),
        message
    );
}

sockaddr_in6 make_ipv6_endpoint(const std::string& address, std::uint16_t port) {
    sockaddr_in6 endpoint{};

    endpoint.sin6_family = AF_INET6;
    endpoint.sin6_port = htons(port);

    if (::inet_pton(AF_INET6, address.c_str(), &endpoint.sin6_addr ) == 1) {
        return endpoint;
    }

    in_addr ipv4_address{};

    if (::inet_pton(AF_INET, address.c_str(), &ipv4_address) == 1) {

        endpoint.sin6_addr.s6_addr[10] = 0xff;
        endpoint.sin6_addr.s6_addr[11] = 0xff;

        std::memcpy(
            &endpoint.sin6_addr.s6_addr[12],
            &ipv4_address,
            sizeof(ipv4_address)
        );

        return endpoint;
    }

    throw std::invalid_argument("Invalid IPv4 or IPv6 address");
}

UDPEndpoint convert_endpoint(const sockaddr_storage& source) {
    char address_buffer[INET6_ADDRSTRLEN]{};

    if (source.ss_family == AF_INET6) {
        const auto* endpoint = reinterpret_cast<const sockaddr_in6*>(&source);

        const in6_addr& address = endpoint->sin6_addr;

        if (IN6_IS_ADDR_V4MAPPED(&address)) {
            in_addr ipv4_address{};

            std::memcpy(&ipv4_address, &address.s6_addr[12], sizeof(ipv4_address));

            if (::inet_ntop(AF_INET, &ipv4_address, address_buffer, INET_ADDRSTRLEN) == nullptr) {
                throw_socket_error("Failed to convert IPv4 address");
            }

            return {
                address_buffer,
                ntohs(endpoint->sin6_port)
            };
        }

        if (::inet_ntop(AF_INET6, &address, address_buffer, sizeof(address_buffer)) == nullptr) {
            throw_socket_error("Failed to convert IPv6 address");
        }

        return {
            address_buffer,
            ntohs(endpoint->sin6_port)
        };
    }

    if (source.ss_family == AF_INET) {
        const auto* endpoint =
            reinterpret_cast<const sockaddr_in*>(&source);

        if (::inet_ntop(
                AF_INET,
                &endpoint->sin_addr,
                address_buffer,
                INET_ADDRSTRLEN
            ) == nullptr) {
            throw_socket_error("Failed to convert IPv4 address");
        }

        return {
            address_buffer,
            ntohs(endpoint->sin_port)
        };
    }

    throw std::runtime_error("Unsupported address family");
}

}

UDPSocket::UDPSocket() : socket_fd(-1) {

    socket_fd = ::socket(
        AF_INET6,
        SOCK_DGRAM,
        0
    );

    if (socket_fd == -1) {
        throw_socket_error("Failed to create UDP socket");
    }

    // Позволяваме IPv4 и IPv6 върху един socket.
    int ipv6_only = 0;

    if (::setsockopt(
            socket_fd,
            IPPROTO_IPV6,
            IPV6_V6ONLY,
            &ipv6_only,
            sizeof(ipv6_only)
        ) == -1) {

        const int error = errno;
        close();
        errno = error;

        throw_socket_error("Failed to configure dual-stack UDP socket");
    }

    const int flags = ::fcntl(socket_fd, F_GETFL, 0);

    if (flags == -1 ||
        ::fcntl(socket_fd, F_SETFL, flags | O_NONBLOCK) == -1) {

        const int error = errno;
        close();
        errno = error;

        throw_socket_error("Failed to configure non-blocking UDP socket");
    }
}

UDPSocket::~UDPSocket() {
    close();
}

UDPSocket::UDPSocket(UDPSocket&& other) noexcept : socket_fd(std::exchange(other.socket_fd, -1)) {}

UDPSocket& UDPSocket::operator=(UDPSocket&& other) noexcept {
    if (this != &other) {
        close();
        socket_fd = std::exchange(other.socket_fd, -1);
    }

    return *this;
}

void UDPSocket::bind(const std::string& address, std::uint16_t port) {
    if (!is_open()) {
        throw std::logic_error("Cannot bind a closed UDP socket");
    }

    const sockaddr_in6 endpoint =
        make_ipv6_endpoint(address, port);

    if (::bind(
            socket_fd,
            reinterpret_cast<const sockaddr*>(&endpoint),
            sizeof(endpoint)
        ) == -1) {
        throw_socket_error("Failed to bind UDP socket");
    }
}

std::optional<std::vector<std::uint8_t>> UDPSocket::receive(UDPEndpoint& sender) {
    if (!is_open()) {
        throw std::logic_error("Cannot receive from a closed UDP socket");
    }

    constexpr std::size_t MAX_UDP_PACKET_SIZE = 65535;

    std::vector<std::uint8_t> buffer(MAX_UDP_PACKET_SIZE);

    sockaddr_storage source{};
    socklen_t source_length = sizeof(source);

    ssize_t received;

    do {
        received = ::recvfrom(
            socket_fd,
            buffer.data(),
            buffer.size(),
            0,
            reinterpret_cast<sockaddr*>(&source),
            &source_length
        );
    } while (received == -1 && errno == EINTR);

    if (received == -1) {
        if (errno == EAGAIN || errno == EWOULDBLOCK) {
            return std::nullopt;
        }

        throw_socket_error("Failed to receive UDP datagram");
    }

    buffer.resize(static_cast<std::size_t>(received));

    sender = convert_endpoint(source);

    return buffer;
}

bool UDPSocket::send(std::span<const std::uint8_t> data, const UDPEndpoint& destination) const {
    if (!is_open()) {
        throw std::logic_error("Cannot send using a closed UDP socket");
    }

    const sockaddr_in6 endpoint = make_ipv6_endpoint(destination.address, destination.port);

    ssize_t sent;

    do {
        sent = ::sendto(
            socket_fd,
            data.data(),
            data.size(),
            0,
            reinterpret_cast<const sockaddr*>(&endpoint),
            sizeof(endpoint)
        );
    } while (sent == -1 && errno == EINTR);

    if (sent == -1) {
        if (errno == EAGAIN || errno == EWOULDBLOCK) {
            return false;
        }

        throw_socket_error("Failed to send UDP datagram");
    }

    return static_cast<std::size_t>(sent) == data.size();
}

int UDPSocket::native_handle() const noexcept {
    return socket_fd;
}

bool UDPSocket::is_open() const noexcept {
    return socket_fd != -1;
}

void UDPSocket::close() noexcept {
    if (socket_fd != -1) {
        ::close(socket_fd);
        socket_fd = -1;
    }
}

UDPEndpoint UDPSocket::local_endpoint() const {
    if (!is_open()) {
        throw std::logic_error(
            "Cannot get endpoint of a closed UDP socket"
        );
    }

    sockaddr_storage endpoint{};
    socklen_t endpoint_length = sizeof(endpoint);

    if (::getsockname(
            socket_fd,
            reinterpret_cast<sockaddr*>(&endpoint),
            &endpoint_length
        ) == -1) {
        throw_socket_error("Failed to get local UDP endpoint");
    }

    return convert_endpoint(endpoint);
}

}
