#ifndef RECURSIVE_RESOLVER_HPP
#define RECURSIVE_RESOLVER_HPP

#include "resolver/recursive/RootHints.hpp"
#include "resolver/UpstreamTransport.hpp"
#include "resolver/Resolver.hpp"
#include <cstddef>

namespace resolver {

class RecursiveResolver final : public Resolver {
public:
    explicit RecursiveResolver(UpstreamTransport& _transport, const RootHints& _root_hints, std::size_t _max_iterations = 16);

    void async_resolve(DNSMessage _request, CompletionHandler _handler) override;

private:
    UpstreamTransport& transport;
    const RootHints& root_hints;
    std::size_t max_iterations;
};

}

#endif
