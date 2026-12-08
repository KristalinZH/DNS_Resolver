#include "runtime/Reactor.hpp"
#include "network/UDPSocket.hpp"
#include <catch2/catch_test_macros.hpp>
#include <optional>
#include <cstdint>
#include <chrono>
#include <thread>
#include <vector>

using namespace std::chrono_literals;

TEST_CASE("Reactor sends completions published from another thread", "[integration][runtime][concurrency]")
{
    runtime::Reactor reactor(
        "127.0.0.1",
        0,
        [](std::span<const std::uint8_t>,
           const network::UDPEndpoint&)
            -> std::optional<std::vector<std::uint8_t>>
        {
            return std::nullopt;
        }
    );

    network::UDPSocket client;
    client.bind("127.0.0.1", 0);

    const auto server_endpoint = reactor.local_endpoint();
    const auto client_endpoint = client.local_endpoint();

    std::jthread reactor_thread([&reactor] {
        reactor.run();
    });

    const std::vector<std::uint8_t> expected_payload{
        0x12, 0x34, 0x81, 0x80
    };

    // Simulate a Worker publishing a completed DNS response.
    reactor.post_completion({
        client_endpoint,
        expected_payload
    });

    // Wait for the UDP response.
    std::optional<std::vector<std::uint8_t>> received_payload;

    const auto deadline =
        std::chrono::steady_clock::now() + 1s;

    network::UDPEndpoint sender{};

    while (std::chrono::steady_clock::now() < deadline) {
        received_payload = client.receive(sender);

        if (received_payload.has_value()) {
            break;
        }

        std::this_thread::sleep_for(1ms);
    }

    // Always stop and join before making assertions.
    reactor.stop();
    reactor_thread.join();

    REQUIRE(received_payload.has_value());

    REQUIRE(sender.address == server_endpoint.address);
    REQUIRE(sender.port == server_endpoint.port);

    REQUIRE(*received_payload == expected_payload);
}
