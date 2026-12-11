#include "runtime/Reactor.hpp"
#include "runtime/EventLoop.hpp"
#include <catch2/catch_test_macros.hpp>
#include <exception>
#include <stdexcept>
#include <optional>
#include <cstdint>
#include <atomic>
#include <string>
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

TEST_CASE("Reactor receives a UDP datagram and sends a response", "[runtime][reactor]") {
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
            _completion(
                std::vector<std::uint8_t>(
                    _request.begin(),
                    _request.end()
                )
            );
        }
    );

    EventLoopRunner runner(event_loop);

    network::UDPSocket client;
    client.bind("127.0.0.1", 0);

    const std::vector<std::uint8_t> request{
        0x12, 0x34, 0x56, 0x78
    };

    REQUIRE(client.send(request, reactor.local_endpoint()));

    std::optional<std::vector<std::uint8_t>> response;
    network::UDPEndpoint sender{};

    REQUIRE(wait_until([&] {
        response = client.receive(sender);
        return response.has_value();
    }));

    REQUIRE(*response == request);

    const auto server_endpoint = reactor.local_endpoint();

    REQUIRE(sender.address == server_endpoint.address);
    REQUIRE(sender.port == server_endpoint.port);

    runner.rethrow_if_failed();
}

TEST_CASE("Reactor handles a request without sending a response", "[runtime][reactor]") {
    runtime::EventLoop event_loop;
    std::atomic<std::size_t> handler_calls{0};

    runtime::Reactor reactor(
        event_loop,
        "127.0.0.1",
        0,
        [&handler_calls](
            std::span<const std::uint8_t>,
            const network::UDPEndpoint&,
            runtime::DatagramCompletionHandler _completion
        ) {
            handler_calls.fetch_add(1);
            _completion(std::nullopt);
        }
    );

    EventLoopRunner runner(event_loop);

    network::UDPSocket client;
    client.bind("127.0.0.1", 0);

    const std::vector<std::uint8_t> request{0x01, 0x02};

    REQUIRE(client.send(request, reactor.local_endpoint()));

    REQUIRE(wait_until([&] {
        return handler_calls.load() == 1;
    }));

    runner.rethrow_if_failed();
}

TEST_CASE("Reactor does not invoke handler when no datagram arrives", "[runtime][reactor]") {
    runtime::EventLoop event_loop;
    std::atomic<std::size_t> handler_calls{0};

    runtime::Reactor reactor(
        event_loop,
        "127.0.0.1",
        0,
        [&handler_calls](
            std::span<const std::uint8_t>,
            const network::UDPEndpoint&,
            runtime::DatagramCompletionHandler
        ) {
            handler_calls.fetch_add(1);
        }
    );

    EventLoopRunner runner(event_loop);

    std::this_thread::sleep_for(20ms);

    REQUIRE(handler_calls.load() == 0);

    runner.rethrow_if_failed();
}

TEST_CASE("Reactor rejects an empty handler", "[runtime][reactor]") {
    runtime::EventLoop event_loop;

    REQUIRE_THROWS_AS(
        runtime::Reactor(
            event_loop,
            "127.0.0.1",
            0,
            runtime::DatagramHandler{}
        ),
        std::invalid_argument
    );
}

TEST_CASE("Reactor receives an IPv6 UDP datagram and sends a response", "[runtime][reactor][ipv6]") {
    runtime::EventLoop event_loop;

    runtime::Reactor reactor(
        event_loop,
        "::1",
        0,
        [](
            std::span<const std::uint8_t> _request,
            const network::UDPEndpoint&,
            runtime::DatagramCompletionHandler _completion
        ) {
            _completion(
                std::vector<std::uint8_t>(
                    _request.begin(),
                    _request.end()
                )
            );
        }
    );

    EventLoopRunner runner(event_loop);

    network::UDPSocket client;
    client.bind("::1", 0);

    const std::vector<std::uint8_t> request{
        0x12, 0x34, 0x56, 0x78
    };

    REQUIRE(client.send(request, reactor.local_endpoint()));

    std::optional<std::vector<std::uint8_t>> response;
    network::UDPEndpoint sender{};

    REQUIRE(wait_until([&] {
        response = client.receive(sender);
        return response.has_value();
    }));

    REQUIRE(*response == request);

    REQUIRE(sender.address == "::1");
    REQUIRE(sender.port == reactor.local_endpoint().port);

    runner.rethrow_if_failed();
}

TEST_CASE("Reactor passes the IPv6 client endpoint to the handler", "[runtime][reactor][ipv6]") {
    runtime::EventLoop event_loop;

    std::atomic<bool> handler_called{false};
    std::atomic<bool> correct_endpoint{false};

    network::UDPSocket client;
    client.bind("::1", 0);

    const auto client_endpoint = client.local_endpoint();

    runtime::Reactor reactor(
        event_loop,
        "::1",
        0,
        [&](
            std::span<const std::uint8_t>,
            const network::UDPEndpoint& _sender,
            runtime::DatagramCompletionHandler _completion
        ) {
            correct_endpoint.store(
                _sender.address == client_endpoint.address &&
                _sender.port == client_endpoint.port
            );

            handler_called.store(true);
            _completion(std::nullopt);
        }
    );

    EventLoopRunner runner(event_loop);

    const std::vector<std::uint8_t> request{
        0xAA, 0xBB
    };

    REQUIRE(client.send(request, reactor.local_endpoint()));

    REQUIRE(wait_until([&] {
        return handler_called.load();
    }));

    REQUIRE(correct_endpoint.load());

    runner.rethrow_if_failed();
}