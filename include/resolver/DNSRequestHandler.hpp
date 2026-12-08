#ifndef DNS_REQUEST_HANDLER_HPP
#define DNS_REQUEST_HANDLER_HPP

#include "dns_protocol/DNSMessage.hpp"

namespace resolver {

class DNSRequestHandler {
public:
    [[nodiscard]]
    DNSMessage handle(const DNSMessage& request) const;
};

}

#endif