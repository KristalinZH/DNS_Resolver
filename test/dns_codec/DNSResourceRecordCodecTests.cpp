#include "dns_codec/DNSResourceRecordCodec.hpp"
#include <catch2/catch_test_macros.hpp>
#include <stdexcept>
#include <cstdint>
#include <limits>
#include <vector>

using namespace dns_codec;

TEST_CASE("DNSResourceRecordCodec encodes an A record", "[DNSResourceRecordCodec]")
{
    DNSResourceRecord record{
        DNSName{"example.com"},
        DNSType::A,
        DNSClass::IN,
        3600,
        {192, 0, 2, 1}
    };

    const auto encoded = encode_resource_record(record);

    const std::vector<std::uint8_t> expected{
        // NAME: example.com
        7, 'e', 'x', 'a', 'm', 'p', 'l', 'e',
        3, 'c', 'o', 'm',
        0,

        // TYPE: A (1)
        0, 1,

        // CLASS: IN (1)
        0, 1,

        // TTL: 3600
        0, 0, 14, 16,

        // RDLENGTH: 4
        0, 4,

        // RDATA: 192.0.2.1
        192, 0, 2, 1
    };

    REQUIRE(encoded == expected);
}

TEST_CASE("DNSResourceRecordCodec decodes an A record", "[DNSResourceRecordCodec]")
{
    const std::vector<std::uint8_t> packet{
        7, 'e', 'x', 'a', 'm', 'p', 'l', 'e',
        3, 'c', 'o', 'm',
        0,
        0, 1,
        0, 1,
        0, 0, 14, 16,
        0, 4,
        192, 0, 2, 1
    };

    const auto decoded = decode_resource_record(packet, 0);

    REQUIRE(decoded.record.name == DNSName{"example.com"});
    REQUIRE(decoded.record.type == DNSType::A);
    REQUIRE(decoded.record.record_class == DNSClass::IN);
    REQUIRE(decoded.record.ttl == 3600);
    REQUIRE(decoded.record.rdata == std::vector<std::uint8_t>{192, 0, 2, 1});
    REQUIRE(decoded.next_offset == packet.size());
}

TEST_CASE("DNSResourceRecordCodec supports decoding at a non-zero offset", "[DNSResourceRecordCodec]")
{
    const std::vector<std::uint8_t> packet{
        0xAA, 0xBB,

        1, 'a', 0,
        0, 1,
        0, 1,
        0, 0, 0, 60,
        0, 4,
        192, 0, 2, 10
    };

    const auto decoded = decode_resource_record(packet, 2);

    REQUIRE(decoded.record.name == DNSName{"a"});
    REQUIRE(decoded.record.ttl == 60);
    REQUIRE(decoded.record.rdata == std::vector<std::uint8_t>{192, 0, 2, 10});
    REQUIRE(decoded.next_offset == packet.size());
}

TEST_CASE("DNSResourceRecordCodec preserves unknown record types and classes", "[DNSResourceRecordCodec]")
{
    const std::vector<std::uint8_t> packet{
        1, 'x', 0,
        0xFD, 0xE8,       // TYPE: 65000
        0x12, 0x34,       // CLASS: 4660
        0, 0, 0, 30,      // TTL: 30
        0, 2,             // RDLENGTH: 2
        0xAB, 0xCD
    };

    const auto decoded = decode_resource_record(packet, 0);

    REQUIRE(
        static_cast<std::uint16_t>(decoded.record.type) == 65000
    );

    REQUIRE(
        static_cast<std::uint16_t>(decoded.record.record_class) == 0x1234
    );

    REQUIRE(decoded.record.rdata == std::vector<std::uint8_t>{0xAB, 0xCD});
}

TEST_CASE("DNSResourceRecordCodec supports an empty RDATA field", "[DNSResourceRecordCodec]")
{
    DNSResourceRecord record{
        DNSName{"example.com"},
        DNSType::TXT,
        DNSClass::IN,
        120,
        {}
    };

    const auto encoded = encode_resource_record(record);
    const auto decoded = decode_resource_record(encoded, 0);

    REQUIRE(decoded.record.rdata.empty());
    REQUIRE(decoded.record.ttl == 120);
    REQUIRE(decoded.next_offset == encoded.size());
}

TEST_CASE("DNSResourceRecordCodec decodes a compressed NAME", "[DNSResourceRecordCodec][Compression]")
{
    const std::vector<std::uint8_t> packet{
        // Existing name at offset 0: www.example.com
        3, 'w', 'w', 'w',
        7, 'e', 'x', 'a', 'm', 'p', 'l', 'e',
        3, 'c', 'o', 'm',
        0,

        // RR NAME: pointer to offset 0
        0xC0, 0x00,

        // TYPE: A
        0, 1,

        // CLASS: IN
        0, 1,

        // TTL: 300
        0, 0, 1, 44,

        // RDLENGTH: 4
        0, 4,

        // RDATA
        203, 0, 113, 5
    };

    const auto decoded = decode_resource_record(packet, 17);

    REQUIRE(decoded.record.name == DNSName{"www.example.com"});
    REQUIRE(decoded.record.type == DNSType::A);
    REQUIRE(decoded.record.ttl == 300);
    REQUIRE(decoded.record.rdata == std::vector<std::uint8_t>{203, 0, 113, 5});
    REQUIRE(decoded.next_offset == packet.size());
}

TEST_CASE("DNSResourceRecordCodec rejects a truncated fixed section", "[DNSResourceRecordCodec]")
{
    const std::vector<std::uint8_t> packet{
        1, 'x', 0,
        0, 1,
        0, 1
        // TTL, RDLENGTH and RDATA are missing
    };

    REQUIRE_THROWS_AS(
        decode_resource_record(packet, 0),
        std::invalid_argument
    );
}

TEST_CASE("DNSResourceRecordCodec rejects RDATA extending beyond packet", "[DNSResourceRecordCodec]")
{
    const std::vector<std::uint8_t> packet{
        1, 'x', 0,
        0, 1,
        0, 1,
        0, 0, 0, 60,
        0, 4,
        192, 0
        // Only 2 bytes provided, but RDLENGTH says 4
    };

    REQUIRE_THROWS_AS(
        decode_resource_record(packet, 0),
        std::invalid_argument
    );
}

TEST_CASE("DNSResourceRecordCodec rejects RDATA larger than 65535 bytes", "[DNSResourceRecordCodec]")
{
    DNSResourceRecord record{
        DNSName{"example.com"},
        DNSType::TXT,
        DNSClass::IN,
        60,
        std::vector<std::uint8_t>(
            static_cast<std::size_t>(
                std::numeric_limits<std::uint16_t>::max()
            ) + 1,
            0
        )
    };

    REQUIRE_THROWS_AS(
        encode_resource_record(record),
        std::invalid_argument
    );
}