#ifndef FORWARDING_RESOLVER_HPP
#define FORWARDING_RESOLVER_HPP

#include "resolver/Resolver.hpp"
#include "resolver/UpstreamTransport.hpp"

namespace resolver {

class ForwardingResolver final : public Resolver {
public:
    ForwardingResolver(UpstreamTransport& _transport, DNSUpstreamEndpoint _upstream);

    void async_resolve(DNSMessage _request, CompletionHandler _handler) override;

private:
    UpstreamTransport& transport;
    DNSUpstreamEndpoint upstream;
};

}

#endif
