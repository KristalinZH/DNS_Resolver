// #include "runtime/Reactor.hpp"
// #include "network/UDPSocket.hpp"
// #include "dns_codec/DNSMessageCodec.hpp"
// #include "resolver/DNSRequestHandler.hpp"
// #include <catch2/catch_test_macros.hpp>
// #include <optional>
// #include <cstdint>
// #include <chrono>
// #include <poll.h>
// #include <vector>
// #include <span>

// TEST_CASE("DNS server handles a DNS query over UDP", "[integration][dns][udp]")
// {
//     using namespace std::chrono_literals;
//     resolver::DNSRequestHandler dnsHandler;

//     runtime::Reactor reactor(
//         "127.0.0.1",
//         0,
//         [&dnsHandler](
//             std::span<const std::uint8_t> packet,
//             const network::UDPEndpoint&
//         ) -> std::optional<std::vector<std::uint8_t>>
//         {
//             const auto request =
//                 dns_codec::decode_message(packet);

//             const auto response =
//                 dnsHandler.handle(request);

//             return dns_codec::encode_message(response);
//         }
//     );

//     network::UDPSocket client;
//     client.bind("127.0.0.1", 0);

//     DNSMessage request;

//     request.header.id = 0xCAFE;
//     request.header.recursion_desired = true;

//     request.questions.emplace_back(
//         DNSName("example.com"),
//         DNSType::A,
//         DNSClass::IN
//     );

//     const auto requestBytes = dns_codec::encode_message(request);

//     REQUIRE(client.send(
//         requestBytes,
//         reactor.local_endpoint()
//     ));

//     const auto deadline = std::chrono::steady_clock::now() + 1s;

//     std::optional<std::vector<std::uint8_t>> received_payload;
//     network::UDPEndpoint sender{};

//     while (std::chrono::steady_clock::now() < deadline) {
//         (void)reactor.run_once(10);

//         received_payload = client.receive(sender);

//         if (received_payload.has_value()) {
//             break;
//         }
//     }

//     REQUIRE(received_payload.has_value());

//     const auto response = dns_codec::decode_message(*received_payload);

//     REQUIRE(response.header.id == 0xCAFE);
//     REQUIRE(response.header.is_response);
//     REQUIRE(response.header.response_code == 0);

//     REQUIRE(response.header.recursion_desired);
//     REQUIRE_FALSE(response.header.recursion_available);

//     REQUIRE(response.questions.size() == 1);
//     REQUIRE(response.questions[0].name == DNSName("example.com"));

//     REQUIRE(response.answers.empty());
// }


#include "runtime/Reactor.hpp"
#include "network/UDPSocket.hpp"
#include "runtime/EventLoop.hpp"
#include "dns_codec/DNSMessageCodec.hpp"
#include "resolver/DNSRequestHandler.hpp"
#include <catch2/catch_test_macros.hpp>
#include <exception>
#include <optional>
#include <cstdint>
#include <chrono>
#include <thread>
#include <vector>
#include <mutex>
#include <span>

using namespace std::chrono_literals;

namespace {

class EventLoopRunner {
public:
    explicit EventLoopRunner(runtime::EventLoop& _event_loop)
        : event_loop(_event_loop),
          thread([this] {
              try {
                  event_loop.run();
              }
              catch (...) {
                  std::lock_guard<std::mutex> lock(exception_mutex);
                  exception = std::current_exception();
              }
          })
    {
    }

    ~EventLoopRunner()
    {
        event_loop.stop();

        if (thread.joinable()) {
            thread.join();
        }
    }

    EventLoopRunner(const EventLoopRunner&) = delete;
    EventLoopRunner& operator=(const EventLoopRunner&) = delete;

    void rethrow_if_failed() const
    {
        std::exception_ptr captured_exception;

        {
            std::lock_guard<std::mutex> lock(exception_mutex);
            captured_exception = exception;
        }

        if (captured_exception) {
            std::rethrow_exception(captured_exception);
        }
    }

private:
    runtime::EventLoop& event_loop;
    mutable std::mutex exception_mutex;
    std::exception_ptr exception;
    std::thread thread;
};

}

TEST_CASE("DNS server handles a DNS query over UDP", "[integration][dns][udp]")
{
    runtime::EventLoop event_loop;
    resolver::DNSRequestHandler dns_handler;

    runtime::Reactor reactor(
        event_loop,
        "127.0.0.1",
        0,
        [&dns_handler](
            std::span<const std::uint8_t> packet,
            const network::UDPEndpoint&
        ) -> std::optional<std::vector<std::uint8_t>>
        {
            const auto request =
                dns_codec::decode_message(packet);

            const auto response =
                dns_handler.handle(request);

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

    const auto request_bytes =
        dns_codec::encode_message(request);

    REQUIRE(client.send(
        request_bytes,
        reactor.local_endpoint()
    ));

    EventLoopRunner runner(event_loop);

    const auto deadline =
        std::chrono::steady_clock::now() + 1s;

    std::optional<std::vector<std::uint8_t>> received_payload;
    network::UDPEndpoint sender{};

    while (std::chrono::steady_clock::now() < deadline) {
        received_payload = client.receive(sender);

        if (received_payload.has_value()) {
            break;
        }

        std::this_thread::sleep_for(1ms);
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

    const auto server_endpoint = reactor.local_endpoint();

    REQUIRE(sender.address == server_endpoint.address);
    REQUIRE(sender.port == server_endpoint.port);

    runner.rethrow_if_failed();
}
