#include "network/UDPSocket.hpp"
#include <catch2/catch_test_macros.hpp>
#include <sys/socket.h>
#include <arpa/inet.h>
#include <stdexcept>
#include <cstdint>
#include <utility>
#include <chrono>
#include <vector>
#include <string>
#include <poll.h>
#include <array>

namespace {

std::uint16_t get_bound_port(const network::UDPSocket& socket)
{
    sockaddr_in address{};
    socklen_t address_length = sizeof(address);

    const int result = ::getsockname(
        socket.native_handle(),
        reinterpret_cast<sockaddr*>(&address),
        &address_length
    );

    if (result == -1) {
        throw std::runtime_error("getsockname failed");
    }

    return ntohs(address.sin_port);
}

bool wait_for_data(const network::UDPSocket& socket)
{
    pollfd descriptor{};
    descriptor.fd = socket.native_handle();
    descriptor.events = POLLIN;

    const int result = ::poll(&descriptor, 1, 1000);

    return result > 0 && (descriptor.revents & POLLIN) != 0;
}

}

TEST_CASE("UDPSocket can be created", "[network][udp]")
{
    network::UDPSocket socket;

    REQUIRE(socket.is_open());
    REQUIRE(socket.native_handle() >= 0);
}

TEST_CASE("UDPSocket can bind to a local address", "[network][udp]")
{
    network::UDPSocket socket;

    REQUIRE_NOTHROW(socket.bind("127.0.0.1", 0));
    REQUIRE(socket.is_open());
    REQUIRE(get_bound_port(socket) != 0);
}

TEST_CASE("UDPSocket rejects an invalid bind address", "[network][udp]")
{
    network::UDPSocket socket;

    REQUIRE_THROWS_AS(
        socket.bind("not-an-ip-address", 5353),
        std::invalid_argument
    );
}

TEST_CASE("UDPSocket supports move construction", "[network][udp]")
{
    network::UDPSocket original;

    const int original_handle = original.native_handle();

    network::UDPSocket moved(std::move(original));

    REQUIRE_FALSE(original.is_open());
    REQUIRE(moved.is_open());
    REQUIRE(moved.native_handle() == original_handle);
}

TEST_CASE("UDPSocket supports move assignment", "[network][udp]")
{
    network::UDPSocket original;
    network::UDPSocket destination;

    const int original_handle = original.native_handle();

    destination = std::move(original);

    REQUIRE_FALSE(original.is_open());
    REQUIRE(destination.is_open());
    REQUIRE(destination.native_handle() == original_handle);
}

TEST_CASE("Moved-from UDPSocket cannot receive or send", "[network][udp]")
{
    network::UDPSocket original;
    network::UDPSocket moved(std::move(original));

    network::UDPEndpoint endpoint{"127.0.0.1", 5353};
    const std::array<std::uint8_t, 1> data{42};

    REQUIRE_THROWS_AS(
        original.receive(endpoint),
        std::logic_error
    );

    REQUIRE_THROWS_AS(
        original.send(data, endpoint),
        std::logic_error
    );
}

TEST_CASE("UDPSocket can send and receive a UDP datagram", "[network][udp]")
{
    network::UDPSocket server;
    network::UDPSocket client;

    server.bind("127.0.0.1", 0);

    const std::uint16_t server_port = get_bound_port(server);

    const std::vector<std::uint8_t> message{
        'h', 'e', 'l', 'l', 'o'
    };

    const network::UDPEndpoint server_endpoint{
        "127.0.0.1",
        server_port
    };

    REQUIRE(client.send(message, server_endpoint));
    REQUIRE(wait_for_data(server));

    network::UDPEndpoint sender{};

    const auto received = server.receive(sender);

    REQUIRE(received.has_value());
    REQUIRE(*received == message);
    REQUIRE(sender.address == "127.0.0.1");
    REQUIRE(sender.port != 0);

    const std::vector<std::uint8_t> response{
        'w', 'o', 'r', 'l', 'd'
    };

    const network::UDPEndpoint client_endpoint{
        sender.address,
        sender.port
    };

    REQUIRE(server.send(response, client_endpoint));
    REQUIRE(wait_for_data(client));

    network::UDPEndpoint response_sender{};

    const auto received_response = client.receive(response_sender);

    REQUIRE(received_response.has_value());
    REQUIRE(*received_response == response);
    REQUIRE(response_sender.address == "127.0.0.1");
    REQUIRE(response_sender.port == server_port);
}

TEST_CASE("UDPSocket rejects an invalid destination address", "[network][udp]")
{
    network::UDPSocket socket;

    const std::array<std::uint8_t, 1> data{42};

    const network::UDPEndpoint invalid_destination{
        "invalid-address",
        5353
    };

    REQUIRE_THROWS_AS(
        socket.send(data, invalid_destination),
        std::invalid_argument
    );
}

TEST_CASE("UDPSocket returns nullopt when no data is available", "[network][udp]")
{
    network::UDPSocket socket;
    socket.bind("127.0.0.1", 0);

    network::UDPEndpoint sender{};

    const auto result = socket.receive(sender);

    REQUIRE_FALSE(result.has_value());
}

TEST_CASE("UDPSocket can receive an empty UDP datagram", "[network][udp]")
{
    network::UDPSocket server;
    network::UDPSocket client;

    server.bind("127.0.0.1", 0);

    const network::UDPEndpoint destination{
        "127.0.0.1",
        get_bound_port(server)
    };

    const std::vector<std::uint8_t> empty_message;

    REQUIRE(client.send(empty_message, destination));
    REQUIRE(wait_for_data(server));

    network::UDPEndpoint sender{};

    const auto result = server.receive(sender);

    REQUIRE(result.has_value());
    REQUIRE(result->empty());
}

TEST_CASE("UDPSocket returns its assigned local endpoint", "[network][udp]")
{
    network::UDPSocket socket;
    socket.bind("127.0.0.1", 0);

    const auto endpoint = socket.local_endpoint();

    REQUIRE(endpoint.address == "127.0.0.1");
    REQUIRE(endpoint.port != 0);
}

TEST_CASE("UDPSocket local endpoint can be used as a destination", "[network][udp]")
{
    network::UDPSocket server;
    network::UDPSocket client;

    server.bind("127.0.0.1", 0);
    client.bind("127.0.0.1", 0);

    const auto destination = server.local_endpoint();

    const std::vector<std::uint8_t> message{
        0x12, 0x34, 0x56
    };

    REQUIRE(client.send(message, destination));
    REQUIRE(wait_for_data(server));

    network::UDPEndpoint sender{};
    const auto received = server.receive(sender);

    REQUIRE(received.has_value());
    REQUIRE(*received == message);
    REQUIRE(sender.address == "127.0.0.1");
    REQUIRE(sender.port == client.local_endpoint().port);
}
TEST_CASE("UDPSocket rejects local endpoint access after move", "[network][udp]")
{
    network::UDPSocket original;

    original.bind("127.0.0.1", 0);

    network::UDPSocket moved(std::move(original));

    REQUIRE(moved.is_open());
    REQUIRE_FALSE(original.is_open());

    REQUIRE_THROWS_AS(
        original.local_endpoint(),
        std::logic_error
    );
}

TEST_CASE("UDPSocket can bind to an IPv6 local address", "[network][udp][ipv6]")
{
    network::UDPSocket socket;

    REQUIRE_NOTHROW(socket.bind("::1", 0));

    const auto endpoint = socket.local_endpoint();

    REQUIRE(endpoint.address == "::1");
    REQUIRE(endpoint.port != 0);
}

TEST_CASE("UDPSocket can send and receive an IPv6 UDP datagram", "[network][udp][ipv6]")
{
    network::UDPSocket server;
    network::UDPSocket client;

    server.bind("::1", 0);

    const auto server_endpoint = server.local_endpoint();

    const std::vector<std::uint8_t> message{
        'i', 'p', 'v', '6'
    };

    REQUIRE(client.send(message, server_endpoint));
    REQUIRE(wait_for_data(server));

    network::UDPEndpoint sender{};

    const auto received = server.receive(sender);

    REQUIRE(received.has_value());
    REQUIRE(*received == message);
    REQUIRE(sender.address == "::1");
    REQUIRE(sender.port != 0);

    const std::vector<std::uint8_t> response{
        'o', 'k'
    };

    REQUIRE(server.send(response, sender));
    REQUIRE(wait_for_data(client));

    network::UDPEndpoint response_sender{};

    const auto received_response = client.receive(response_sender);

    REQUIRE(received_response.has_value());
    REQUIRE(*received_response == response);
    REQUIRE(response_sender.address == "::1");
    REQUIRE(response_sender.port == server_endpoint.port);
}

TEST_CASE("UDPSocket supports IPv4 communication through a dual-stack socket", "[network][udp][ipv6]")
{
    network::UDPSocket server;
    network::UDPSocket client;

    server.bind("127.0.0.1", 0);

    const auto destination = server.local_endpoint();

    REQUIRE(destination.address == "127.0.0.1");
    REQUIRE(destination.port != 0);

    const std::vector<std::uint8_t> message{
        0x12, 0x34, 0x56
    };

    REQUIRE(client.send(message, destination));
    REQUIRE(wait_for_data(server));

    network::UDPEndpoint sender{};

    const auto received = server.receive(sender);

    REQUIRE(received.has_value());
    REQUIRE(*received == message);
    REQUIRE(sender.address == "127.0.0.1");
    REQUIRE(sender.port != 0);
}

TEST_CASE("UDPSocket rejects an invalid IPv6 address", "[network][udp][ipv6]")
{
    network::UDPSocket socket;

    REQUIRE_THROWS_AS(
        socket.bind("not-an-ipv6-address", 5353),
        std::invalid_argument
    );

    const std::array<std::uint8_t, 1> data{42};

    const network::UDPEndpoint invalid_destination{
        "not-an-ipv6-address",
        5353
    };

    REQUIRE_THROWS_AS(
        socket.send(data, invalid_destination),
        std::invalid_argument
    );
}
