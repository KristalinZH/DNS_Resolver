#include "network/UDPSocket.hpp"
#include <system_error>
#include <netinet/in.h>
#include <sys/socket.h>
#include <arpa/inet.h>
#include <stdexcept>
#include <unistd.h>
#include <utility>
#include <cstring>
#include <fcntl.h>
#include <cerrno>

namespace network {

UDPSocket::UDPSocket() : socket_fd(-1) {
    socket_fd = ::socket(AF_INET, SOCK_DGRAM, 0);

    if (socket_fd == -1) {
        throw std::system_error(
            errno,
            std::generic_category(),
            "Failed to create UDP socket"
        );
    }

    const int flags = ::fcntl(socket_fd, F_GETFL, 0);

    if (flags == -1 || ::fcntl(socket_fd, F_SETFL, flags | O_NONBLOCK) == -1) {
        const int error = errno;
        close();

        throw std::system_error(
            error,
            std::generic_category(),
            "Failed to configure non-blocking UDP socket"
        );
    }
}

UDPSocket::~UDPSocket() {
    close();
}

UDPSocket::UDPSocket(UDPSocket&& other) noexcept : socket_fd(std::exchange(other.socket_fd, -1)) {}

UDPSocket& UDPSocket::operator=(UDPSocket&& other) noexcept
{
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

    sockaddr_in endpoint{};

    endpoint.sin_family = AF_INET;
    endpoint.sin_port = htons(port);

    if (::inet_pton(AF_INET, address.c_str(), &endpoint.sin_addr) != 1) {
        throw std::invalid_argument("Invalid IPv4 address");
    }

    if (::bind(socket_fd, reinterpret_cast<const sockaddr*>(&endpoint), sizeof(endpoint)) == -1) {
        throw std::system_error(
            errno,
            std::generic_category(),
            "Failed to bind UDP socket"
        );
    }
}

std::optional<std::vector<std::uint8_t>> UDPSocket::receive(UDPEndpoint& sender) {
    if (!is_open()) {
        throw std::logic_error(
            "Cannot receive from a closed UDP socket"
        );
    }

    constexpr std::size_t MAX_UDP_PACKET_SIZE = 65535;

    std::vector<std::uint8_t> buffer(MAX_UDP_PACKET_SIZE);

    sockaddr_in source{};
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

        throw std::system_error(
            errno,
            std::generic_category(),
            "Failed to receive UDP datagram"
        );
    }

    buffer.resize(static_cast<std::size_t>(received));

    char address_buffer[INET_ADDRSTRLEN]{};

    if (::inet_ntop(AF_INET, &source.sin_addr, address_buffer, sizeof(address_buffer)) == nullptr) {
        throw std::system_error(
            errno,
            std::generic_category(),
            "Failed to convert sender address"
        );
    }

    sender.address = address_buffer;
    sender.port = ntohs(source.sin_port);

    return buffer;
}

bool UDPSocket::send(std::span<const std::uint8_t> data, const UDPEndpoint& destination) const {
    if (!is_open()) {
        throw std::logic_error("Cannot send using a closed UDP socket");
    }

    sockaddr_in endpoint{};

    endpoint.sin_family = AF_INET;
    endpoint.sin_port = htons(destination.port);

    if (::inet_pton(AF_INET, destination.address.c_str(), &endpoint.sin_addr) != 1) {
        throw std::invalid_argument("Invalid destination IPv4 address");
    }

    const ssize_t sent = ::sendto(
        socket_fd,
        data.data(),
        data.size(),
        0,
        reinterpret_cast<const sockaddr*>(&endpoint),
        sizeof(endpoint)
    );

    if (sent == -1) {
        if (errno == EAGAIN || errno == EWOULDBLOCK) {
            return false;
        }

        throw std::system_error(
            errno,
            std::generic_category(),
            "Failed to send UDP datagram"
        );
    }

    return static_cast<std::size_t>(sent) == data.size();
}

int UDPSocket::native_handle() const noexcept
{
    return socket_fd;
}

bool UDPSocket::is_open() const noexcept
{
    return socket_fd != -1;
}

void UDPSocket::close() noexcept
{
    if (socket_fd != -1) {
        ::close(socket_fd);
        socket_fd = -1;
    }
}

UDPEndpoint UDPSocket::local_endpoint() const
{
    if (!is_open()) {
        throw std::logic_error(
            "Cannot get endpoint of a closed UDP socket"
        );
    }

    sockaddr_in endpoint{};
    socklen_t endpoint_length = sizeof(endpoint);

    if (::getsockname(socket_fd, reinterpret_cast<sockaddr*>(&endpoint), &endpoint_length) == -1) {
        throw std::system_error(
            errno,
            std::generic_category(),
            "Failed to get local UDP endpoint"
        );
    }

    char address_buffer[INET_ADDRSTRLEN]{};

    if (::inet_ntop(AF_INET, &endpoint.sin_addr, address_buffer, sizeof(address_buffer)) == nullptr) {
        throw std::system_error(
            errno,
            std::generic_category(),
            "Failed to convert local address"
        );
    }

    return {
        address_buffer,
        ntohs(endpoint.sin_port)
    };
}

}
