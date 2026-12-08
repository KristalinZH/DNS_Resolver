#include "dns_codec/DNSNameCodec.hpp"
#include <catch2/catch_test_macros.hpp>
#include <stdexcept>
#include <cstdint>
#include <vector>

TEST_CASE("DNSNameCodec encodes a simple domain name", "[DNSNameCodec]") {
    const DNSName name{"example.com"};

    const std::vector<std::uint8_t> expected{
        7,
        'e', 'x', 'a', 'm', 'p', 'l', 'e',
        3,
        'c', 'o', 'm',
        0
    };

    REQUIRE(dns_codec::encode_name(name) == expected);
}

TEST_CASE("DNSNameCodec encodes a name with multiple labels", "[DNSNameCodec]") {
    const DNSName name{"www.example.com"};

    const std::vector<std::uint8_t> expected{
        3,
        'w', 'w', 'w',
        7,
        'e', 'x', 'a', 'm', 'p', 'l', 'e',
        3,
        'c', 'o', 'm',
        0
    };

    REQUIRE(dns_codec::encode_name(name) == expected);
}

TEST_CASE("DNSNameCodec encodes the root domain", "[DNSNameCodec]") {
    const DNSName name{"."};

    const std::vector<std::uint8_t> expected{0};

    REQUIRE(dns_codec::encode_name(name) == expected);
}

TEST_CASE("DNSNameCodec handles a name with a trailing dot", "[DNSNameCodec]") {
    const DNSName name{"example.com."};

    const std::vector<std::uint8_t> expected{
        7,
        'e', 'x', 'a', 'm', 'p', 'l', 'e',
        3,
        'c', 'o', 'm',
        0
    };

    REQUIRE(dns_codec::encode_name(name) == expected);
}

TEST_CASE("DNSNameCodec encodes a single-label name", "[DNSNameCodec]") {
    const DNSName name{"localhost"};

    const std::vector<std::uint8_t> expected{
        9,
        'l', 'o', 'c', 'a', 'l', 'h', 'o', 's', 't',
        0
    };

    REQUIRE(dns_codec::encode_name(name) == expected);
}

TEST_CASE("DNSNameCodec decodes a simple domain name", "[DNSNameCodec]") {
    const std::vector<std::uint8_t> packet{
        7, 'e', 'x', 'a', 'm', 'p', 'l', 'e',
        3, 'c', 'o', 'm',
        0
    };

    const auto decoded = dns_codec::decode_name(packet, 0);

    REQUIRE(decoded.name == DNSName{"example.com"});
    REQUIRE(decoded.next_offset == packet.size());
}

TEST_CASE("DNSNameCodec decodes a name with multiple labels", "[DNSNameCodec]") {
    const std::vector<std::uint8_t> packet{
        3, 'w', 'w', 'w',
        7, 'e', 'x', 'a', 'm', 'p', 'l', 'e',
        3, 'c', 'o', 'm',
        0
    };

    const auto decoded = dns_codec::decode_name(packet, 0);

    REQUIRE(decoded.name == DNSName{"www.example.com"});
    REQUIRE(decoded.next_offset == packet.size());
}

TEST_CASE("DNSNameCodec decodes the root domain", "[DNSNameCodec]") {
    const std::vector<std::uint8_t> packet{0};

    const auto decoded = dns_codec::decode_name(packet, 0);

    REQUIRE(decoded.name.is_root());
    REQUIRE(decoded.next_offset == 1);
}

TEST_CASE("DNSNameCodec decodes a name at a non-zero offset", "[DNSNameCodec]") {
    const std::vector<std::uint8_t> packet{
        0xFF, 0xFF,
        3, 'w', 'w', 'w',
        0
    };

    const auto decoded = dns_codec::decode_name(packet, 2);

    REQUIRE(decoded.name == DNSName{"www"});
    REQUIRE(decoded.next_offset == 7);
}

TEST_CASE("DNSNameCodec rejects an offset outside the packet", "[DNSNameCodec]") {
    const std::vector<std::uint8_t> packet{0};

    REQUIRE_THROWS_AS(
        dns_codec::decode_name(packet, 1),
        std::invalid_argument
    );
}

TEST_CASE("DNSNameCodec rejects an incomplete label", "[DNSNameCodec]") {
    const std::vector<std::uint8_t> packet{
        5, 'h', 'e', 'l'
    };

    REQUIRE_THROWS_AS(
        dns_codec::decode_name(packet, 0),
        std::invalid_argument
    );
}

TEST_CASE("DNSNameCodec rejects a name without a terminator", "[DNSNameCodec]") {
    const std::vector<std::uint8_t> packet{
        3, 'w', 'w', 'w'
    };

    REQUIRE_THROWS_AS(
        dns_codec::decode_name(packet, 0),
        std::invalid_argument
    );
}

TEST_CASE("DNSNameCodec rejects unsupported compression pointers", "[DNSNameCodec]") {
    const std::vector<std::uint8_t> packet{
        0xC0, 0x0C
    };

    REQUIRE_THROWS_AS(
        dns_codec::decode_name(packet, 0),
        std::invalid_argument
    );
}

TEST_CASE("DNSNameCodec decodes a compression pointer", "[DNSNameCodec][Compression]") {
    const std::vector<std::uint8_t> packet{
        3, 'w', 'w', 'w',
        7, 'e', 'x', 'a', 'm', 'p', 'l', 'e',
        3, 'c', 'o', 'm',
        0,

        0xC0, 0x00
    };

    const auto decoded = dns_codec::decode_name(packet, 17);

    REQUIRE(decoded.name == DNSName{"www.example.com"});
    REQUIRE(decoded.next_offset == 19);
}

TEST_CASE("DNSNameCodec preserves the original offset after compression", "[DNSNameCodec][Compression]") {
    const std::vector<std::uint8_t> packet{
        3, 'w', 'w', 'w',
        7, 'e', 'x', 'a', 'm', 'p', 'l', 'e',
        3, 'c', 'o', 'm',
        0,

        0xC0, 0x00,
        0x12, 0x34
    };

    const auto decoded = dns_codec::decode_name(packet, 17);

    REQUIRE(decoded.name == DNSName{"www.example.com"});
    REQUIRE(decoded.next_offset == 19);

    REQUIRE(packet[decoded.next_offset] == 0x12);
    REQUIRE(packet[decoded.next_offset + 1] == 0x34);
}

TEST_CASE("DNSNameCodec decodes labels followed by a compression pointer", "[DNSNameCodec][Compression]") {
    const std::vector<std::uint8_t> packet{
        7, 'e', 'x', 'a', 'm', 'p', 'l', 'e',
        3, 'c', 'o', 'm',
        0,

        3, 'w', 'w', 'w',
        0xC0, 0x00
    };

    const auto decoded = dns_codec::decode_name(packet, 13);

    REQUIRE(decoded.name == DNSName{"www.example.com"});
    REQUIRE(decoded.next_offset == 19);
}

TEST_CASE("DNSNameCodec rejects a compression pointer loop", "[DNSNameCodec][Compression]") {
    const std::vector<std::uint8_t> packet{
        0xC0, 0x00
    };

    REQUIRE_THROWS_AS(
        dns_codec::decode_name(packet, 0),
        std::invalid_argument
    );
}

TEST_CASE("DNSNameCodec rejects a pointer outside the packet", "[DNSNameCodec][Compression]") {
    const std::vector<std::uint8_t> packet{
        0xC0, 0x10
    };

    REQUIRE_THROWS_AS(
        dns_codec::decode_name(packet, 0),
        std::invalid_argument
    );
}

TEST_CASE("DNSNameCodec rejects a forward compression pointer", "[DNSNameCodec][Compression]") {
    const std::vector<std::uint8_t> packet{
        0xC0, 0x02,
        0
    };

    REQUIRE_THROWS_AS(
        dns_codec::decode_name(packet, 0),
        std::invalid_argument
    );
}

TEST_CASE("DNSNameCodec rejects an incomplete compression pointer", "[DNSNameCodec][Compression]") {
    const std::vector<std::uint8_t> packet{
        0xC0
    };

    REQUIRE_THROWS_AS(
        dns_codec::decode_name(packet, 0),
        std::invalid_argument
    );
}
