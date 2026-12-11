
#ifndef DNS_REQUEST_HANDLER_HPP
#define DNS_REQUEST_HANDLER_HPP

#include "resolver/Resolver.hpp"

namespace resolver {

class DNSRequestHandler {
public:
    using CompletionHandler = Resolver::CompletionHandler;

    explicit DNSRequestHandler(Resolver& _resolver);

    void async_handle(DNSMessage _request, CompletionHandler _handler);

private:
    Resolver& resolver;
};

}

#endif
