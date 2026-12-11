#include "runtime/Reactor.hpp"
#include "runtime/EventLoop.hpp"
#include "network/UDPSocket.hpp"
#include "resolver/Resolver.hpp"
#include "dns_codec/DNSMessageCodec.hpp"
#include "resolver/DNSRequestHandler.hpp"
#include <catch2/catch_test_macros.hpp>
#include <exception>
#include <optional>
#include <cstdint>
#include <utility>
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

    ~EventLoopRunner() {
        event_loop.stop();

        if (thread.joinable()) {
            thread.join();
        }
    }

    EventLoopRunner(const EventLoopRunner&) = delete;
    EventLoopRunner& operator=(const EventLoopRunner&) = delete;

    void rethrow_if_failed() const {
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

class MockResolver final : public resolver::Resolver {
public:
    void async_resolve(DNSMessage _request, CompletionHandler _handler) override {
        DNSMessage response;

        response.header.id = _request.header.id;
        response.header.is_response = true;
        response.header.opcode = _request.header.opcode;
        response.header.recursion_desired = _request.header.recursion_desired;
        response.header.recursion_available = true;
        response.header.response_code = 0;

        response.questions = std::move(_request.questions);

        _handler(std::move(response));
    }
};

template <typename Predicate>
bool wait_until(Predicate _predicate) {
    const auto deadline =
        std::chrono::steady_clock::now() + 1s;

    while (std::chrono::steady_clock::now() < deadline) {
        if (_predicate()) {
            return true;
        }

        std::this_thread::sleep_for(1ms);
    }

    return _predicate();
}

}

TEST_CASE("DNS server handles a DNS query over UDP", "[integration][dns][udp]") {
    runtime::EventLoop event_loop;

    MockResolver mock_resolver;
    resolver::DNSRequestHandler dns_handler(mock_resolver);

    runtime::Reactor reactor(
        event_loop,
        "127.0.0.1",
        0,
        [&dns_handler](
            std::span<const std::uint8_t> _packet,
            const network::UDPEndpoint&,
            runtime::DatagramCompletionHandler _completion
        ) {
            try {
                auto request =
                    dns_codec::decode_message(_packet);

                // dns_handler.async_handle(
                //     std::move(request),
                //     [_completion = std::move(_completion)](
                //         DNSMessage _response
                //     ) mutable {
                //         _completion(
                //             dns_codec::encode_message(_response)
                //         );
                //     }
                // );
                
                dns_handler.async_handle(
                    std::move(request),
                    [_completion](
                        DNSMessage _response
                    ) mutable {
                        _completion(
                            dns_codec::encode_message(_response)
                        );
                    }
                );
            }
            catch (...) {
                _completion(std::nullopt);
            }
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

    std::optional<std::vector<std::uint8_t>> received_payload;
    network::UDPEndpoint sender{};

    REQUIRE(wait_until([&] {
        received_payload = client.receive(sender);
        return received_payload.has_value();
    }));

    const auto response =
        dns_codec::decode_message(*received_payload);

    REQUIRE(response.header.id == 0xCAFE);
    REQUIRE(response.header.is_response);
    REQUIRE(response.header.response_code == 0);

    REQUIRE(response.header.recursion_desired);
    REQUIRE(response.header.recursion_available);

    REQUIRE(response.questions.size() == 1);
    REQUIRE(response.questions[0].name == DNSName("example.com"));
    REQUIRE(response.questions[0].type == DNSType::A);
    REQUIRE(response.questions[0].record_class == DNSClass::IN);

    REQUIRE(response.answers.empty());

    const auto server_endpoint = reactor.local_endpoint();

    REQUIRE(sender.address == server_endpoint.address);
    REQUIRE(sender.port == server_endpoint.port);

    runner.rethrow_if_failed();
}
