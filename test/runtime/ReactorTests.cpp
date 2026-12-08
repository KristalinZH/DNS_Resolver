#include "runtime/Reactor.hpp"
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <chrono>
#include <poll.h>
#include <vector>

TEST_CASE("Reactor receives a UDP datagram and sends a response", "[runtime][reactor]")
{
    runtime::Reactor reactor(
        "127.0.0.1",
        0,
        [](std::span<const std::uint8_t> request,
           const network::UDPEndpoint&)
        {
            return std::optional<std::vector<std::uint8_t>>{
                std::vector<std::uint8_t>(
                    request.begin(),
                    request.end()
                )
            };
        }
    );

    network::UDPSocket client;
    client.bind("127.0.0.1", 0);

    const std::vector<std::uint8_t> request{
        0x12, 0x34, 0x56, 0x78
    };

    REQUIRE(client.send(request, reactor.local_endpoint()));

    const auto processed = reactor.run_once(1000);

    REQUIRE(processed == 1);

    pollfd descriptor{};
    descriptor.fd = client.native_handle();
    descriptor.events = POLLIN;

    REQUIRE(::poll(&descriptor, 1, 1000) == 1);

    network::UDPEndpoint sender{};
    const auto response = client.receive(sender);

    REQUIRE(response.has_value());
    REQUIRE(*response == request);
}

TEST_CASE("Reactor handles a request without sending a response", "[runtime][reactor]")
{
    std::size_t handler_calls = 0;

    runtime::Reactor reactor(
        "127.0.0.1",
        0,
        [&handler_calls](
            std::span<const std::uint8_t>,
            const network::UDPEndpoint&
        ) -> std::optional<std::vector<std::uint8_t>>
        {
            ++handler_calls;
            return std::nullopt;
        }
    );

    network::UDPSocket client;
    client.bind("127.0.0.1", 0);

    const std::vector<std::uint8_t> request{0x01, 0x02};

    REQUIRE(client.send(request, reactor.local_endpoint()));

    REQUIRE(reactor.run_once(1000) == 1);
    REQUIRE(handler_calls == 1);
}

TEST_CASE("Reactor returns zero when no datagram arrives", "[runtime][reactor]")
{
    runtime::Reactor reactor(
        "127.0.0.1",
        0,
        [](std::span<const std::uint8_t>,
           const network::UDPEndpoint&)
        {
            return std::optional<std::vector<std::uint8_t>>{};
        }
    );

    REQUIRE(reactor.run_once(0) == 0);
}

TEST_CASE("Reactor rejects an empty handler", "[runtime][reactor]")
{
    REQUIRE_THROWS_AS(
        runtime::Reactor(
            "127.0.0.1",
            0,
            runtime::DatagramHandler{}
        ),
        std::invalid_argument
    );
}