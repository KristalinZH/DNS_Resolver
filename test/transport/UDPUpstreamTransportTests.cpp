#include "transport/UDPUpstreamTransport.hpp"
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <atomic>
#include <chrono>
#include <future>
#include <thread>
#include <vector>

using namespace std::chrono_literals;

class FakeDNSServer {
public:
    explicit FakeDNSServer(bool _respond, bool _malformed = false) : respond(_respond), malformed(_malformed)
    {
        socket.bind("127.0.0.1", 0);
        endpoint = socket.local_endpoint();

        running.store(true);

        worker = std::thread([this]() {
            server_loop();
        });
    }

    explicit FakeDNSServer(bool _respond, bool _malformed, const std::string& _address) : respond(_respond), malformed(_malformed)
    {
        socket.bind(_address, 0);
        endpoint = socket.local_endpoint();

        running.store(true);

        worker = std::thread([this]() {
            server_loop();
        });
    }

    ~FakeDNSServer()
    {
        running.store(false);

        if (worker.joinable()) {
            worker.join();
        }
    }

    FakeDNSServer(const FakeDNSServer&) = delete;
    FakeDNSServer& operator=(const FakeDNSServer&) = delete;

    [[nodiscard]]
    resolver::DNSUpstreamEndpoint upstream_endpoint() const
    {
        return {
            endpoint.address,
            endpoint.port
        };
    }

    [[nodiscard]]
    std::size_t request_count() const noexcept
    {
        return requests_received.load();
    }

private:
    network::UDPSocket socket;
    network::UDPEndpoint endpoint;

    bool respond;
    bool malformed;

    std::atomic<bool> running{false};
    std::atomic<std::size_t> requests_received{0};

    std::thread worker;

    void server_loop()
    {
        while (running.load()) {
            network::UDPEndpoint sender;

            auto request = socket.receive(sender);

            if (!request.has_value()) {
                std::this_thread::sleep_for(1ms);
                continue;
            }

            requests_received.fetch_add(1);

            if (!respond) {
                continue;
            }

            auto response = std::move(*request);

            if (malformed) {
                // Keep only the transaction ID.
                response.resize(2);
            }
            else {
                // Set QR = 1 to mark this packet as a DNS response.
                response[2] |= 0x80;
            }

            static_cast<void>(socket.send(response, sender));
        }
    }
};

class EventLoopRunner {
public:
    explicit EventLoopRunner(runtime::EventLoop& _event_loop)
        : event_loop(_event_loop),
          worker([this]() {
              try {
                  event_loop.run();
              }
              catch (...) {
                  exception = std::current_exception();
              }
          })
    {
    }

    ~EventLoopRunner()
    {
        event_loop.stop();

        if (worker.joinable()) {
            worker.join();
        }
    }

    EventLoopRunner(const EventLoopRunner&) = delete;
    EventLoopRunner& operator=(const EventLoopRunner&) = delete;

private:
    runtime::EventLoop& event_loop;
    std::thread worker;
    std::exception_ptr exception;
};

static std::vector<std::uint8_t> make_dns_query()
{
    return std::vector<std::uint8_t>(12, 0);
}

TEST_CASE("UDPUpstreamTransport receives a valid DNS response", "[upstreamtransport][udp]")
{
    FakeDNSServer server(true);

    runtime::EventLoop event_loop;
    runtime::TimerQueue timer_queue(event_loop);

    transport::UDPUpstreamTransport upstream(
        event_loop,
        timer_queue,
        500ms,
        0
    );

    EventLoopRunner runner(event_loop);

    std::promise<resolver::UpstreamResult> promise;
    auto future = promise.get_future();

    const auto request_id = upstream.async_query(
        server.upstream_endpoint(),
        make_dns_query(),
        [&promise](resolver::UpstreamResult _result) {
            promise.set_value(std::move(_result));
        }
    );

    REQUIRE(request_id != 0);

    REQUIRE(future.wait_for(2s) == std::future_status::ready);

    const auto result = future.get();

    REQUIRE(result.status == resolver::UpstreamStatus::success);
    REQUIRE(result.response.size() == 12);

    // QR must be set in the received response.
    REQUIRE((result.response[2] & 0x80) != 0);
}

TEST_CASE("UDPUpstreamTransport retries requests after timeout", "[upstreamtransport][udp]")
{
    FakeDNSServer server(false);

    runtime::EventLoop event_loop;
    runtime::TimerQueue timer_queue(event_loop);

    constexpr std::size_t max_retries = 2;

    transport::UDPUpstreamTransport upstream(
        event_loop,
        timer_queue,
        50ms,
        max_retries
    );

    EventLoopRunner runner(event_loop);

    std::promise<resolver::UpstreamResult> promise;
    auto future = promise.get_future();

    static_cast<void>(upstream.async_query(
        server.upstream_endpoint(),
        make_dns_query(),
        [&promise](resolver::UpstreamResult _result) {
            promise.set_value(std::move(_result));
        }
    ));

    REQUIRE(future.wait_for(2s) == std::future_status::ready);

    const auto result = future.get();

    REQUIRE(result.status == resolver::UpstreamStatus::timeout);

    // One initial request + two retries.
    REQUIRE(server.request_count() == max_retries + 1);
}

TEST_CASE("UDPUpstreamTransport rejects malformed DNS responses", "[upstreamtransport][udp]")
{
    FakeDNSServer server(true, true);

    runtime::EventLoop event_loop;
    runtime::TimerQueue timer_queue(event_loop);

    transport::UDPUpstreamTransport upstream(
        event_loop,
        timer_queue,
        500ms,
        0
    );

    EventLoopRunner runner(event_loop);

    std::promise<resolver::UpstreamResult> promise;
    auto future = promise.get_future();

    static_cast<void>(upstream.async_query(
        server.upstream_endpoint(),
        make_dns_query(),
        [&promise](resolver::UpstreamResult _result) {
            promise.set_value(std::move(_result));
        }
    ));

    REQUIRE(future.wait_for(2s) == std::future_status::ready);

    const auto result = future.get();

    REQUIRE(result.status == resolver::UpstreamStatus::invalid_response);
    REQUIRE(result.response.empty());
}

TEST_CASE("UDPUpstreamTransport receives a DNS response over IPv6", "[upstreamtransport][udp][ipv6]")
{
    FakeDNSServer server(true, false, "::1");

    REQUIRE(server.upstream_endpoint().address == "::1");

    runtime::EventLoop event_loop;
    runtime::TimerQueue timer_queue(event_loop);

    transport::UDPUpstreamTransport upstream(
        event_loop,
        timer_queue,
        500ms,
        0
    );

    EventLoopRunner runner(event_loop);

    std::promise<resolver::UpstreamResult> promise;
    auto future = promise.get_future();

    const auto request_id = upstream.async_query(
        server.upstream_endpoint(),
        make_dns_query(),
        [&promise](resolver::UpstreamResult _result) {
            promise.set_value(std::move(_result));
        }
    );

    REQUIRE(request_id != 0);
    REQUIRE(future.wait_for(2s) == std::future_status::ready);

    const auto result = future.get();

    REQUIRE(result.status == resolver::UpstreamStatus::success);
    REQUIRE(result.response.size() == 12);
    REQUIRE((result.response[2] & 0x80) != 0);
    REQUIRE(server.request_count() == 1);
}

TEST_CASE("UDPUpstreamTransport retries IPv6 requests after timeout", "[upstreamtransport][udp][ipv6]")
{
    FakeDNSServer server(false, false, "::1");

    runtime::EventLoop event_loop;
    runtime::TimerQueue timer_queue(event_loop);

    constexpr std::size_t max_retries = 2;

    transport::UDPUpstreamTransport upstream(
        event_loop,
        timer_queue,
        50ms,
        max_retries
    );

    EventLoopRunner runner(event_loop);

    std::promise<resolver::UpstreamResult> promise;
    auto future = promise.get_future();

    static_cast<void>(upstream.async_query(
        server.upstream_endpoint(),
        make_dns_query(),
        [&promise](resolver::UpstreamResult _result) {
            promise.set_value(std::move(_result));
        }
    ));

    REQUIRE(future.wait_for(2s) == std::future_status::ready);

    const auto result = future.get();

    REQUIRE(result.status == resolver::UpstreamStatus::timeout);
    REQUIRE(server.request_count() == max_retries + 1);
}

TEST_CASE("UDPUpstreamTransport rejects malformed IPv6 DNS responses", "[upstreamtransport][udp][ipv6]")
{
    FakeDNSServer server(true, true, "::1");

    runtime::EventLoop event_loop;
    runtime::TimerQueue timer_queue(event_loop);

    transport::UDPUpstreamTransport upstream(
        event_loop,
        timer_queue,
        500ms,
        0
    );

    EventLoopRunner runner(event_loop);

    std::promise<resolver::UpstreamResult> promise;
    auto future = promise.get_future();

    static_cast<void>(upstream.async_query(
        server.upstream_endpoint(),
        make_dns_query(),
        [&promise](resolver::UpstreamResult _result) {
            promise.set_value(std::move(_result));
        }
    ));

    REQUIRE(future.wait_for(2s) == std::future_status::ready);

    const auto result = future.get();

    REQUIRE(result.status == resolver::UpstreamStatus::invalid_response);
    REQUIRE(result.response.empty());
}