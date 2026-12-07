#ifndef DNS_QUESTION_HPP
#define DNS_QUESTION_HPP

#include "dns_protocol/DNSName.hpp"
#include "dns_protocol/DNSTypes.hpp"

struct DNSQuestion {
    DNSName name;
    DNSType type;
    DNSClass record_class;

    DNSQuestion(
        DNSName name,
        DNSType type,
        DNSClass record_class
    );
};

#endif
