#ifndef RESOLVER_HPP
#define RESOLVER_HPP

#include "dns_protocol/DNSMessage.hpp"
#include <functional>
#include <utility>

namespace resolver {

class Resolver {
public:
    using CompletionHandler = std::function<void(DNSMessage)>;

    virtual ~Resolver() = default;

    virtual void async_resolve( DNSMessage _request, CompletionHandler _handler) = 0;
};

}

#endif
