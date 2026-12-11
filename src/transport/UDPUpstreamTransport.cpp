#include "transport/UDPUpstreamTransport.hpp"
#include <netinet/in.h>
#include <arpa/inet.h>
#include <algorithm>
#include <exception>
#include <stdexcept>
#include <iostream>
#include <utility>
#include <array>

namespace {

struct NormalizedAddress {
    int family{};
    std::array<std::uint8_t, 16> bytes{};
};

bool normalize_address(const std::string& address, NormalizedAddress& result) noexcept
{
    in_addr ipv4{};

    if (inet_pton(AF_INET, address.c_str(), &ipv4) == 1) {
        result.family = AF_INET;

        const auto* bytes =
            reinterpret_cast<const std::uint8_t*>(&ipv4);

        std::copy(bytes, bytes + 4, result.bytes.begin());

        return true;
    }

    in6_addr ipv6{};

    if (inet_pton(AF_INET6, address.c_str(), &ipv6) == 1) {
        if (IN6_IS_ADDR_V4MAPPED(&ipv6)) {
            result.family = AF_INET;

            std::copy(
                ipv6.s6_addr + 12,
                ipv6.s6_addr + 16,
                result.bytes.begin()
            );
        }
        else {
            result.family = AF_INET6;

            std::copy(
                ipv6.s6_addr,
                ipv6.s6_addr + 16,
                result.bytes.begin()
            );
        }

        return true;
    }

    return false;
}

}

namespace transport {

UDPUpstreamTransport::UDPUpstreamTransport(
    runtime::EventLoop& _event_loop,
    runtime::TimerQueue& _timer_queue,
    std::chrono::milliseconds _timeout,
    std::size_t _max_retries
)
    : event_loop(_event_loop),
      timer_queue(_timer_queue),
      timeout(_timeout),
      max_retries(_max_retries)
{
    if (timeout.count() <= 0) {
        throw std::invalid_argument("UDP timeout must be positive");
    }

    socket.bind("::", 0);

    event_loop.register_io(
        socket.native_handle(),
        runtime::IOInterest::read,
        [this](const runtime::IOEvent& _event) {
            handle_io_event(_event);
        }
    );
}

UDPUpstreamTransport::~UDPUpstreamTransport() {
    // The EventLoop must already be stopped and its thread joined.
    // No timer callback or I/O callback may still be executing.

    for (auto& [transaction_id, request] : pending_requests) {
        static_cast<void>(transaction_id);

        if (request.timer_id != 0) {
            static_cast<void>(timer_queue.cancel(request.timer_id));
        }
    }

    pending_requests.clear();

    // The socket is closed automatically by its destructor.
    // Deliberately do not unregister it here: EventLoop registration
    // changes must happen before stopping the loop or on its own thread.
}

resolver::UpstreamRequestId UDPUpstreamTransport::async_query(
    const resolver::DNSUpstreamEndpoint& _destination,
    std::vector<std::uint8_t> _query,
    CompletionHandler _handler
)
{
    if (!_handler) {
        throw std::invalid_argument("Completion handler must not be empty");
    }

    if (_destination.address.empty() || _destination.port == 0) {
        throw std::invalid_argument("Invalid upstream endpoint");
    }

    if (_query.size() < 12) {
        throw std::invalid_argument("DNS query must contain a complete header");
    }

    // A query must have QR = 0.
    if ((_query[2] & 0x80) != 0) {
        throw std::invalid_argument("DNS message is not a query");
    }

    const auto request_id =
        next_request_id.fetch_add(1, std::memory_order_relaxed);

    event_loop.post(
        [this,
         request_id,
         destination = _destination,
         query = std::move(_query),
         handler = std::move(_handler)]() mutable {

            start_request(
                request_id,
                std::move(destination),
                std::move(query),
                std::move(handler)
            );
        }
    );

    return request_id;
}

void UDPUpstreamTransport::start_request(
    resolver::UpstreamRequestId _request_id,
    resolver::DNSUpstreamEndpoint _destination,
    std::vector<std::uint8_t> _query,
    CompletionHandler _handler
)
{
    std::uint16_t transaction_id;

    try {
        transaction_id = allocate_transaction_id();
    }
    catch (...) {
        try {
            _handler({resolver::UpstreamStatus::network_error, {}});
        }
        catch (...) {
            // A user callback must not terminate the EventLoop.
        }

        return;
    }

    _query[0] = static_cast<std::uint8_t>(transaction_id >> 8);
    _query[1] = static_cast<std::uint8_t>(transaction_id & 0xFF);

    PendingRequest request{
        _request_id,
        std::move(_destination),
        std::move(_query),
        std::move(_handler),
        0,
        max_retries
    };

    pending_requests.emplace(transaction_id, std::move(request));

    send_request(transaction_id);
}

void UDPUpstreamTransport::handle_io_event(const runtime::IOEvent& _event) {
    if (_event.error || _event.hangup) {
        while (!pending_requests.empty()) {
            complete_request(pending_requests.begin()->first, {resolver::UpstreamStatus::network_error, {}});
        }

        return;
    }

    if (_event.readable) {
        handle_readable_event();
    }
}

void UDPUpstreamTransport::handle_readable_event() {
    while (true) {
        network::UDPEndpoint sender;

        auto response = socket.receive(sender);

        if (!response.has_value()) {
            break;
        }

        handle_response(std::move(*response), sender);
    }
}

void UDPUpstreamTransport::handle_response(std::vector<std::uint8_t> _response, const network::UDPEndpoint& _sender) {
    // We need at least the two transaction ID bytes.
    if (_response.size() < 2) {
        return;
    }

    const auto transaction_id =
        static_cast<std::uint16_t>(
            (static_cast<std::uint16_t>(_response[0]) << 8) |
            static_cast<std::uint16_t>(_response[1])
        );

    const auto it = pending_requests.find(transaction_id);

    if (it == pending_requests.end()) {
        // Unknown or already completed request.
        return;
    }

    if (!matches_endpoint(it->second.destination, _sender)) {
        // Ignore responses from unexpected endpoints.
        return;
    }

    // A DNS response must contain the complete 12-byte header
    // and have QR = 1.
    if (_response.size() < 12 || (_response[2] & 0x80) == 0) {
        complete_request(transaction_id, {resolver::UpstreamStatus::invalid_response, {}});

        return;
    }

    complete_request(transaction_id, {resolver::UpstreamStatus::success, std::move(_response)});
}

void UDPUpstreamTransport::handle_timeout(std::uint16_t _transaction_id) {
    const auto it = pending_requests.find(_transaction_id);

    if (it == pending_requests.end()) {
        return;
    }

    it->second.timer_id = 0;

    if (it->second.retries_remaining > 0) {
        --it->second.retries_remaining;
        send_request(_transaction_id);
        return;
    }

    complete_request(_transaction_id, {resolver::UpstreamStatus::timeout, {}});
}

void UDPUpstreamTransport::send_request(std::uint16_t _transaction_id) {
    const auto it = pending_requests.find(_transaction_id);

    if (it == pending_requests.end()) {
        return;
    }

    const network::UDPEndpoint destination{it->second.destination.address, it->second.destination.port};

    try {
        const bool sent = socket.send(it->second.query, destination);

        if (!sent) {
            complete_request(_transaction_id, {resolver::UpstreamStatus::network_error, {}});

            return;
        }

        it->second.timer_id = timer_queue.schedule_after(
            timeout,
            [this, _transaction_id]() {
                handle_timeout(_transaction_id);
            }
        );
    }
    catch (...) {
        complete_request(_transaction_id, {resolver::UpstreamStatus::network_error, {}});
    }
}

void UDPUpstreamTransport::complete_request(std::uint16_t _transaction_id, resolver::UpstreamResult _result) {
    const auto it = pending_requests.find(_transaction_id);

    if (it == pending_requests.end()) {
        return;
    }

    auto handler = std::move(it->second.handler);
    const auto timer_id = it->second.timer_id;

    pending_requests.erase(it);

    if (timer_id != 0) {
        static_cast<void>(timer_queue.cancel(timer_id));
    }

    try {
        handler(std::move(_result));
    }
    catch (...) {
        // User callbacks must not unwind through the EventLoop.
    }
}

std::uint16_t UDPUpstreamTransport::allocate_transaction_id() {
    // There are 65536 possible DNS transaction IDs.
    for (std::size_t i = 0; i <= 65535; ++i) {
        const auto candidate = next_transaction_id++;

        if (!pending_requests.contains(candidate)) {
            return candidate;
        }
    }

    throw std::runtime_error("No available DNS transaction IDs");
}

bool UDPUpstreamTransport::matches_endpoint(const resolver::DNSUpstreamEndpoint& _expected, const network::UDPEndpoint& _actual) noexcept {
    if (_expected.port != _actual.port) {
        return false;
    }

    NormalizedAddress expected{};
    NormalizedAddress actual{};

    if (!normalize_address(_expected.address, expected) || !normalize_address(_actual.address, actual)) {
        return false;
    }

    if (expected.family != actual.family) {
        return false;
    }

    const std::size_t address_size = expected.family == AF_INET ? 4 : 16;

    return std::equal(
        expected.bytes.begin(),
        expected.bytes.begin() + address_size,
        actual.bytes.begin()
    );
}

}
