#include "runtime/Reactor.hpp"
#include "network/UDPSocket.hpp"
#include "dns_codec/DNSMessageCodec.hpp"
#include "resolver/DNSRequestHandler.hpp"
#include <catch2/catch_test_macros.hpp>
#include <optional>
#include <cstdint>
#include <chrono>
#include <poll.h>
#include <vector>
#include <span>

TEST_CASE("DNS server handles a DNS query over UDP", "[integration][dns][udp]")
{
    using namespace std::chrono_literals;
    resolver::DNSRequestHandler dnsHandler;

    runtime::Reactor reactor(
        "127.0.0.1",
        0,
        [&dnsHandler](
            std::span<const std::uint8_t> packet,
            const network::UDPEndpoint&
        ) -> std::optional<std::vector<std::uint8_t>>
        {
            const auto request =
                dns_codec::decode_message(packet);

            const auto response =
                dnsHandler.handle(request);

            return dns_codec::encode_message(response);
        }
    );

    network::UDPSocket client;
    client.bind("127.0.0.1", 0);

    DNSMessage request;

    request.header.id = 0xCAFE;
    request.header.recursion_desired = true;

    request.questions.emplace_back(
        DNSName("example.com"),
        DNSType::A,
        DNSClass::IN
    );

    const auto requestBytes = dns_codec::encode_message(request);

    REQUIRE(client.send(
        requestBytes,
        reactor.local_endpoint()
    ));

    const auto deadline = std::chrono::steady_clock::now() + 1s;

    std::optional<std::vector<std::uint8_t>> received_payload;
    network::UDPEndpoint sender{};

    while (std::chrono::steady_clock::now() < deadline) {
        (void)reactor.run_once(10);

        received_payload = client.receive(sender);

        if (received_payload.has_value()) {
            break;
        }
    }

    REQUIRE(received_payload.has_value());

    const auto response = dns_codec::decode_message(*received_payload);

    REQUIRE(response.header.id == 0xCAFE);
    REQUIRE(response.header.is_response);
    REQUIRE(response.header.response_code == 0);

    REQUIRE(response.header.recursion_desired);
    REQUIRE_FALSE(response.header.recursion_available);

    REQUIRE(response.questions.size() == 1);
    REQUIRE(response.questions[0].name == DNSName("example.com"));

    REQUIRE(response.answers.empty());
}