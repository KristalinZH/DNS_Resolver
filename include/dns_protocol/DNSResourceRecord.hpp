#ifndef DNS_RESOURCE_RECORD_HPP
#define DNS_RESOURCE_RECORD_HPP

#include "DNSName.hpp"
#include "DNSTypes.hpp"

#include <cstdint>
#include <vector>

struct DNSResourceRecord {
    DNSName name;
    DNSType type;
    DNSClass record_class;

    std::uint32_t ttl{0};

    std::vector<std::uint8_t> rdata;
};

#endif
