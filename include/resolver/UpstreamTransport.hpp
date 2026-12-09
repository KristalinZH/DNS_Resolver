#ifndef UPSTREAM_TRANSPORT_HPP
#define UPSTREAM_TRANSPORT_HPP

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace resolver {

using UpstreamRequestId = std::uint64_t;

struct DNSUpstreamEndpoint {
    std::string address;
    std::uint16_t port{53};
};

enum class UpstreamStatus {
    success,
    timeout,
    network_error,
    invalid_response
};

struct UpstreamResult {
    UpstreamStatus status;
    std::vector<std::uint8_t> response;
};

class UpstreamTransport {
public:
    using CompletionHandler = std::function<void(UpstreamResult)>;

    virtual ~UpstreamTransport() = default;

    virtual UpstreamRequestId async_query(const DNSUpstreamEndpoint& _destination, std::vector<std::uint8_t> _query, CompletionHandler _handler) = 0;
};

}

#endif


/*

#ifndef UDP_UPSTREAM_TRANSPORT_HPP
#define UDP_UPSTREAM_TRANSPORT_HPP

#include "resolver/UpstreamTransport.hpp"

#include <chrono>
#include <cstddef>
#include <memory>

namespace resolution_adapter {

class UDPUpstreamTransport final : public resolver::UpstreamTransport {
public:
    explicit UDPUpstreamTransport(
        std::chrono::milliseconds _timeout = std::chrono::seconds(1),
        std::size_t _max_retries = 1
    );

    ~UDPUpstreamTransport() override;

    UDPUpstreamTransport(const UDPUpstreamTransport&) = delete;
    UDPUpstreamTransport& operator=(const UDPUpstreamTransport&) = delete;

    [[nodiscard]]
    resolver::UpstreamRequestId async_query(
        const resolver::DNSUpstreamEndpoint& _destination,
        std::vector<std::uint8_t> _query,
        CompletionHandler _handler
    ) override;

    void shutdown();

private:
    class Impl;

    std::unique_ptr<Impl> impl;
};

} // namespace resolution_adapter

#endif

*/