#ifndef DNS_TYPES_HPP
#define DNS_TYPES_HPP

#include <cstdint>

// DNS Resource Record types (TYPE).
enum class DNSType : std::uint16_t {
    A     = 1,
    NS    = 2,
    CNAME = 5,
    SOA   = 6,
    PTR   = 12,
    MX    = 15,
    TXT   = 16,
    AAAA  = 28,
    SRV   = 33,
    OPT   = 41,
    ANY   = 255,
    CAA   = 257
};

// DNS classes (CLASS).
enum class DNSClass : std::uint16_t {
    IN   = 1,
    CH   = 3,
    HS   = 4,
    NONE = 254,
    ANY  = 255
};

#endif
