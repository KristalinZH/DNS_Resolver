#include "dns_protocol/DNSResourceRecord.hpp"
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <vector>

TEST_CASE("DNSResourceRecord stores the provided values", "[DNSResourceRecord]") {
    DNSResourceRecord record{
        DNSName{"example.com"},
        DNSType::A,
        DNSClass::IN,
        300,
        {93, 184, 216, 34}
    };

    REQUIRE(record.name == DNSName{"example.com"});
    REQUIRE(record.type == DNSType::A);
    REQUIRE(record.record_class == DNSClass::IN);
    REQUIRE(record.ttl == 300);

    REQUIRE(record.rdata.size() == 4);
    REQUIRE(record.rdata[0] == 93);
    REQUIRE(record.rdata[1] == 184);
    REQUIRE(record.rdata[2] == 216);
    REQUIRE(record.rdata[3] == 34);
}

TEST_CASE("DNSResourceRecord supports IPv6-sized RDATA", "[DNSResourceRecord]") {
    DNSResourceRecord record{
        DNSName{"example.com"},
        DNSType::AAAA,
        DNSClass::IN,
        600,
        {
            0x20, 0x01, 0x0d, 0xb8,
            0x00, 0x00, 0x00, 0x00,
            0x00, 0x00, 0x00, 0x00,
            0x00, 0x00, 0x00, 0x01
        }
    };

    REQUIRE(record.type == DNSType::AAAA);
    REQUIRE(record.rdata.size() == 16);
}

TEST_CASE("DNSResourceRecord supports domain-name RDATA", "[DNSResourceRecord]") {
    DNSResourceRecord record{
        DNSName{"example.com"},
        DNSType::NS,
        DNSClass::IN,
        3600,
        {3, 'n', 's', '1', 7, 'e', 'x', 'a', 'm',
         'p', 'l', 'e', 0}
    };

    REQUIRE(record.type == DNSType::NS);
    REQUIRE_FALSE(record.rdata.empty());
}

TEST_CASE("DNSResourceRecord supports unknown record types", "[DNSResourceRecord]") {
    DNSResourceRecord record{
        DNSName{"example.com"},
        static_cast<DNSType>(65000),
        DNSClass::IN,
        120,
        {0x12, 0x34, 0x56}
    };

    REQUIRE(static_cast<std::uint16_t>(record.type) == 65000);
    REQUIRE(record.rdata.size() == 3);
}

TEST_CASE("DNSResourceRecord supports empty RDATA", "[DNSResourceRecord]") {
    DNSResourceRecord record{
        DNSName{"example.com"},
        DNSType::A,
        DNSClass::IN,
        0,
        {}
    };

    REQUIRE(record.ttl == 0);
    REQUIRE(record.rdata.empty());
}
