#ifndef UDP_UPSTREAM_TRANSPORT_HPP
#define UDP_UPSTREAM_TRANSPORT_HPP

#include "network/UDPSocket.hpp"
#include "runtime/EventLoop.hpp"
#include "runtime/TimerQueue.hpp"
#include "resolver/UpstreamTransport.hpp"
#include <unordered_map>
#include <cstddef>
#include <cstdint>
#include <atomic>
#include <chrono>
#include <vector>

namespace transport {

class UDPUpstreamTransport final : public resolver::UpstreamTransport {
public:
    UDPUpstreamTransport(
        runtime::EventLoop& _event_loop,
        runtime::TimerQueue& _timer_queue,
        std::chrono::milliseconds _timeout = std::chrono::milliseconds(2000),
        std::size_t _max_retries = 2
    );

    ~UDPUpstreamTransport() override;

    UDPUpstreamTransport(const UDPUpstreamTransport&) = delete;
    UDPUpstreamTransport& operator=(const UDPUpstreamTransport&) = delete;

    resolver::UpstreamRequestId async_query(
        const resolver::DNSUpstreamEndpoint& _destination,
        std::vector<std::uint8_t> _query,
        CompletionHandler _handler
    ) override;

private:
    struct PendingRequest {
        resolver::UpstreamRequestId request_id;
        resolver::DNSUpstreamEndpoint destination;
        std::vector<std::uint8_t> query;
        CompletionHandler handler;
        runtime::TimerId timer_id;
        std::size_t retries_remaining;
    };

    runtime::EventLoop& event_loop;
    runtime::TimerQueue& timer_queue;

    network::UDPSocket socket;

    std::chrono::milliseconds timeout;
    std::size_t max_retries;

    std::atomic<resolver::UpstreamRequestId> next_request_id{1};
    std::uint16_t next_transaction_id{0};

    std::unordered_map<std::uint16_t, PendingRequest> pending_requests;

    void start_request(
        resolver::UpstreamRequestId _request_id,
        resolver::DNSUpstreamEndpoint _destination,
        std::vector<std::uint8_t> _query,
        CompletionHandler _handler
    );

    void handle_io_event(const runtime::IOEvent& _event);

    void handle_readable_event();

    void handle_response(
        std::vector<std::uint8_t> _response,
        const network::UDPEndpoint& _sender
    );

    void handle_timeout(std::uint16_t _transaction_id);

    void send_request(std::uint16_t _transaction_id);

    void complete_request(std::uint16_t _transaction_id, resolver::UpstreamResult _result);

    [[nodiscard]]
    std::uint16_t allocate_transaction_id();

    [[nodiscard]]
    static bool matches_endpoint(const resolver::DNSUpstreamEndpoint& _expected, const network::UDPEndpoint& _actual) noexcept;
};

}

#endif
