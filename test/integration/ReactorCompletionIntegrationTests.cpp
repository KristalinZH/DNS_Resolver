#include "runtime/Reactor.hpp"
#include "runtime/EventLoop.hpp"
#include "network/UDPSocket.hpp"
#include <catch2/catch_test_macros.hpp>
#include <exception>
#include <optional>
#include <cstdint>
#include <chrono>
#include <thread>
#include <vector>
#include <mutex>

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

}

TEST_CASE("Reactor sends a response produced asynchronously", "[integration][runtime][concurrency]") {
    runtime::EventLoop event_loop;

    runtime::Reactor reactor(
        event_loop,
        "127.0.0.1",
        0,
        [](
            std::span<const std::uint8_t> _request,
            const network::UDPEndpoint&,
            runtime::DatagramCompletionHandler _completion
        ) {
            std::vector<std::uint8_t> response(
                _request.begin(),
                _request.end()
            );

            std::thread(
                [_completion = std::move(_completion),
                 response = std::move(response)]() mutable
                {
                    std::this_thread::sleep_for(10ms);
                    _completion(std::move(response));
                }
            ).detach();
        }
    );

    network::UDPSocket client;
    client.bind("127.0.0.1", 0);

    const auto server_endpoint = reactor.local_endpoint();

    EventLoopRunner runner(event_loop);

    const std::vector<std::uint8_t> expected_payload{
        0x12, 0x34, 0x81, 0x80
    };

    REQUIRE(client.send(expected_payload, server_endpoint));

    std::optional<std::vector<std::uint8_t>> received_payload;
    network::UDPEndpoint sender{};

    const auto deadline =
        std::chrono::steady_clock::now() + 1s;

    while (std::chrono::steady_clock::now() < deadline) {
        received_payload = client.receive(sender);

        if (received_payload.has_value()) {
            break;
        }

        std::this_thread::sleep_for(1ms);
    }

    REQUIRE(received_payload.has_value());

    REQUIRE(sender.address == server_endpoint.address);
    REQUIRE(sender.port == server_endpoint.port);

    REQUIRE(*received_payload == expected_payload);

    runner.rethrow_if_failed();
}
