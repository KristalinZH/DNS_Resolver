#include "dns_codec/DNSNameCodec.hpp"
#include "dns_codec/DNSResourceRecordCodec.hpp"
#include <catch2/catch_test_macros.hpp>
#include <stdexcept>
#include <cstdint>
#include <limits>
#include <vector>

using namespace dns_codec;

namespace {

void append_test_uint16(std::vector<std::uint8_t>& output,  std::uint16_t value) {
    output.push_back(static_cast<std::uint8_t>(value >> 8));
    output.push_back(static_cast<std::uint8_t>(value & 0xFF));
}

void append_test_uint32(std::vector<std::uint8_t>& output, std::uint32_t value) {
    output.push_back(static_cast<std::uint8_t>(value >> 24));
    output.push_back(static_cast<std::uint8_t>((value >> 16) & 0xFF));
    output.push_back(static_cast<std::uint8_t>((value >> 8) & 0xFF));
    output.push_back(static_cast<std::uint8_t>(value & 0xFF));
}

std::vector<std::uint8_t> make_test_resource_record_packet(DNSType type, const std::vector<std::uint8_t>& rdata) {
    std::vector<std::uint8_t> packet =
        dns_codec::encode_name(DNSName("example.com"));

    append_test_uint16(
        packet,
        static_cast<std::uint16_t>(type)
    );

    append_test_uint16(
        packet,
        static_cast<std::uint16_t>(DNSClass::IN)
    );

    append_test_uint32(packet, 300);

    append_test_uint16(
        packet,
        static_cast<std::uint16_t>(rdata.size())
    );

    packet.insert(
        packet.end(),
        rdata.begin(),
        rdata.end()
    );

    return packet;
}

}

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

TEST_CASE("DNSResourceRecordCodec decodes an NS record", "[DNSResourceRecordCodec][RDATA]")
{
    const std::vector<std::uint8_t> packet{
        // NAME: example.com
        7, 'e', 'x', 'a', 'm', 'p', 'l', 'e',
        3, 'c', 'o', 'm', 0,

        // TYPE: NS
        0, 2,

        // CLASS: IN
        0, 1,

        // TTL: 3600
        0, 0, 14, 16,

        // RDLENGTH: 17
        0, 17,

        // RDATA: ns1.example.com
        3, 'n', 's', '1',
        7, 'e', 'x', 'a', 'm', 'p', 'l', 'e',
        3, 'c', 'o', 'm', 0
    };

    const auto decoded = decode_resource_record(packet, 0);

    REQUIRE(decoded.record.type == DNSType::NS);

    const auto decoded_target = decode_name(
        decoded.record.rdata,
        0
    );

    REQUIRE(decoded_target.name == DNSName{"ns1.example.com"});
    REQUIRE(decoded_target.next_offset == decoded.record.rdata.size());
    REQUIRE(decoded.next_offset == packet.size());
}

TEST_CASE("DNSResourceRecordCodec decodes an NS record with compressed RDATA", "[DNSResourceRecordCodec][Compression]")
{
    const std::vector<std::uint8_t> packet{
        // NAME: example.com (offset 0)
        7, 'e', 'x', 'a', 'm', 'p', 'l', 'e',
        3, 'c', 'o', 'm', 0,

        // TYPE: NS
        0, 2,

        // CLASS: IN
        0, 1,

        // TTL: 3600
        0, 0, 14, 16,

        // RDLENGTH: 6
        0, 6,

        // RDATA: ns1 + pointer to example.com at offset 0
        3, 'n', 's', '1',
        0xC0, 0x00
    };

    const auto decoded = decode_resource_record(packet, 0);

    REQUIRE(decoded.record.type == DNSType::NS);

    const auto decoded_target = decode_name(
        decoded.record.rdata,
        0
    );

    REQUIRE(decoded_target.name == DNSName{"ns1.example.com"});
    REQUIRE(decoded_target.next_offset == decoded.record.rdata.size());
    REQUIRE(decoded.next_offset == packet.size());
}

TEST_CASE("DNSResourceRecordCodec decodes a CNAME record with compressed RDATA", "[DNSResourceRecordCodec][Compression]")
{
    const std::vector<std::uint8_t> packet{
        // NAME: www.example.com
        3, 'w', 'w', 'w',
        7, 'e', 'x', 'a', 'm', 'p', 'l', 'e',
        3, 'c', 'o', 'm', 0,

        // TYPE: CNAME
        0, 5,

        // CLASS: IN
        0, 1,

        // TTL: 300
        0, 0, 1, 44,

        // RDLENGTH: 8
        0, 8,

        // RDATA: alias + pointer to example.com at offset 4
        5, 'a', 'l', 'i', 'a', 's',
        0xC0, 0x04
    };

    const auto decoded = decode_resource_record(packet, 0);

    REQUIRE(decoded.record.type == DNSType::CNAME);

    const auto decoded_target = decode_name(
        decoded.record.rdata,
        0
    );

    REQUIRE(decoded_target.name == DNSName{"alias.example.com"});
    REQUIRE(decoded_target.next_offset == decoded.record.rdata.size());
    REQUIRE(decoded.next_offset == packet.size());
}

TEST_CASE("DNSResourceRecordCodec rejects NS RDATA with an incorrect length", "[DNSResourceRecordCodec][RDATA]")
{
    const std::vector<std::uint8_t> packet{
        // NAME: example.com
        7, 'e', 'x', 'a', 'm', 'p', 'l', 'e',
        3, 'c', 'o', 'm', 0,

        // TYPE: NS
        0, 2,

        // CLASS: IN
        0, 1,

        // TTL: 300
        0, 0, 1, 44,

        // RDLENGTH: 5 (incorrect)
        0, 5,

        // RDATA: ns1.example.com (6 bytes)
        3, 'n', 's', '1',
        0xC0, 0x00
    };

    REQUIRE_THROWS_AS(
        decode_resource_record(packet, 0),
        std::invalid_argument
    );
}

TEST_CASE("DNSResourceRecordCodec rejects an invalid compression pointer in NS RDATA", "[DNSResourceRecordCodec][Compression]")
{
    const std::vector<std::uint8_t> packet{
        // NAME: example.com
        7, 'e', 'x', 'a', 'm', 'p', 'l', 'e',
        3, 'c', 'o', 'm', 0,

        // TYPE: NS
        0, 2,

        // CLASS: IN
        0, 1,

        // TTL: 300
        0, 0, 1, 44,

        // RDLENGTH: 2
        0, 2,

        // Pointer to offset 100, outside packet
        0xC0, 0x64
    };

    REQUIRE_THROWS_AS(
        decode_resource_record(packet, 0),
        std::invalid_argument
    );
}


// ---------------------------------------------------------
// MX
// ---------------------------------------------------------

TEST_CASE("DNSResourceRecordCodec decodes compressed MX RDATA", "[dns_codec][resource_record][mx]") {
    // Preference = 10
    // Exchange = compressed pointer to example.com at offset 0.

    const std::vector<std::uint8_t> rdata{
        0x00, 0x0A,
        0xC0, 0x00
    };

    const auto packet = make_test_resource_record_packet(
        DNSType::MX,
        rdata
    );

    const auto decoded =
        dns_codec::decode_resource_record(packet, 0);

    const auto expected_name =
        dns_codec::encode_name(DNSName("example.com"));

    REQUIRE(decoded.record.type == DNSType::MX);
    REQUIRE(decoded.record.record_class == DNSClass::IN);
    REQUIRE(decoded.record.ttl == 300);

    REQUIRE(decoded.record.rdata.size() == 2 + expected_name.size());

    REQUIRE(decoded.record.rdata[0] == 0x00);
    REQUIRE(decoded.record.rdata[1] == 0x0A);

    REQUIRE(
        std::vector<std::uint8_t>(
            decoded.record.rdata.begin() + 2,
            decoded.record.rdata.end()
        ) == expected_name
    );

    REQUIRE(decoded.next_offset == packet.size());
}

// ---------------------------------------------------------
// SOA
// ---------------------------------------------------------

TEST_CASE("DNSResourceRecordCodec decodes compressed SOA RDATA", "[dns_codec][resource_record][soa]") {
    // MNAME = compressed pointer to example.com.
    // RNAME = compressed pointer to example.com.
    // SERIAL = 1
    // REFRESH = 2
    // RETRY = 3
    // EXPIRE = 4
    // MINIMUM = 5

    std::vector<std::uint8_t> rdata{
        0xC0, 0x00,
        0xC0, 0x00
    };

    append_test_uint32(rdata, 1);
    append_test_uint32(rdata, 2);
    append_test_uint32(rdata, 3);
    append_test_uint32(rdata, 4);
    append_test_uint32(rdata, 5);

    const auto packet = make_test_resource_record_packet(
        DNSType::SOA,
        rdata
    );

    const auto decoded =
        dns_codec::decode_resource_record(packet, 0);

    const auto expected_name =
        dns_codec::encode_name(DNSName("example.com"));

    std::vector<std::uint8_t> expected_rdata = expected_name;

    expected_rdata.insert(
        expected_rdata.end(),
        expected_name.begin(),
        expected_name.end()
    );

    append_test_uint32(expected_rdata, 1);
    append_test_uint32(expected_rdata, 2);
    append_test_uint32(expected_rdata, 3);
    append_test_uint32(expected_rdata, 4);
    append_test_uint32(expected_rdata, 5);

    REQUIRE(decoded.record.type == DNSType::SOA);
    REQUIRE(decoded.record.ttl == 300);
    REQUIRE(decoded.record.rdata == expected_rdata);
    REQUIRE(decoded.next_offset == packet.size());
}

// ---------------------------------------------------------
// SRV
// ---------------------------------------------------------

TEST_CASE("DNSResourceRecordCodec decodes compressed SRV RDATA", "[dns_codec][resource_record][srv]") {
    // Priority = 1
    // Weight = 2
    // Port = 443
    // Target = compressed pointer to example.com.

    const std::vector<std::uint8_t> rdata{
        0x00, 0x01,
        0x00, 0x02,
        0x01, 0xBB,
        0xC0, 0x00
    };

    const auto packet = make_test_resource_record_packet(
        DNSType::SRV,
        rdata
    );

    const auto decoded =
        dns_codec::decode_resource_record(packet, 0);

    const auto expected_name =
        dns_codec::encode_name(DNSName("example.com"));

    std::vector<std::uint8_t> expected_rdata{
        0x00, 0x01,
        0x00, 0x02,
        0x01, 0xBB
    };

    expected_rdata.insert(
        expected_rdata.end(),
        expected_name.begin(),
        expected_name.end()
    );

    REQUIRE(decoded.record.type == DNSType::SRV);
    REQUIRE(decoded.record.ttl == 300);
    REQUIRE(decoded.record.rdata == expected_rdata);
    REQUIRE(decoded.next_offset == packet.size());
}
