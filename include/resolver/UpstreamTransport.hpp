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
