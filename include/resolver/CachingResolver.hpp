#ifndef CACHING_RESOLVER_HPP
#define CACHING_RESOLVER_HPP

#include "Resolver.hpp"
#include "cache/DNSCache.hpp"

namespace resolver {

class CachingResolver final : public Resolver {
public:
    CachingResolver(Resolver& _resolver, DNSCache& _cache);

    void async_resolve(DNSMessage _request, CompletionHandler _handler) override;

private:
    Resolver& resolver;
    DNSCache& cache;
};

}

#endif
