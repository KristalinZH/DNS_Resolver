#include "dns_codec/DNSHeaderCodec.hpp"
#include <catch2/catch_test_macros.hpp>
#include <stdexcept>
#include <cstdint>
#include <vector>

TEST_CASE("DNSHeaderCodec encodes an empty header", "[DNSHeaderCodec]") {
    const DNSHeader header{};

    const std::vector<std::uint8_t> expected(12, 0);

    REQUIRE(dns_codec::encode_header(header) == expected);
}

TEST_CASE("DNSHeaderCodec encodes the transaction ID in big endian", "[DNSHeaderCodec]") {
    DNSHeader header;
    header.id = 0x1234;

    const auto encoded = dns_codec::encode_header(header);

    REQUIRE(encoded[0] == 0x12);
    REQUIRE(encoded[1] == 0x34);
}

TEST_CASE("DNSHeaderCodec encodes DNS flags", "[DNSHeaderCodec]") {
    DNSHeader header;

    header.is_response = true;
    header.authoritative_answer = true;
    header.truncated = true;
    header.recursion_desired = true;
    header.recursion_available = true;

    const auto encoded = dns_codec::encode_header(header);

    REQUIRE(encoded[2] == 0x87);
    REQUIRE(encoded[3] == 0x80);
}

TEST_CASE("DNSHeaderCodec encodes opcode and response code", "[DNSHeaderCodec]") {
    DNSHeader header;

    header.opcode = 2;
    header.response_code = 3;

    const auto encoded = dns_codec::encode_header(header);

    REQUIRE(encoded[2] == 0x10);
    REQUIRE(encoded[3] == 0x03);
}

TEST_CASE("DNSHeaderCodec encodes section counts", "[DNSHeaderCodec]") {
    DNSHeader header;

    header.question_count = 1;
    header.answer_count = 2;
    header.authority_count = 3;
    header.additional_count = 4;

    const auto encoded = dns_codec::encode_header(header);

    REQUIRE(encoded[4] == 0x00);
    REQUIRE(encoded[5] == 0x01);

    REQUIRE(encoded[6] == 0x00);
    REQUIRE(encoded[7] == 0x02);

    REQUIRE(encoded[8] == 0x00);
    REQUIRE(encoded[9] == 0x03);

    REQUIRE(encoded[10] == 0x00);
    REQUIRE(encoded[11] == 0x04);
}

TEST_CASE("DNSHeaderCodec decodes a DNS header", "[DNSHeaderCodec]") {
    const std::vector<std::uint8_t> packet{
        0x12, 0x34,
        0x81, 0x80,
        0x00, 0x01,
        0x00, 0x02,
        0x00, 0x03,
        0x00, 0x04
    };

    const auto header = dns_codec::decode_header(packet);

    REQUIRE(header.id == 0x1234);
    REQUIRE(header.is_response);
    REQUIRE(header.recursion_desired);
    REQUIRE(header.recursion_available);

    REQUIRE(header.question_count == 1);
    REQUIRE(header.answer_count == 2);
    REQUIRE(header.authority_count == 3);
    REQUIRE(header.additional_count == 4);
}

TEST_CASE("DNSHeaderCodec preserves all supported flags", "[DNSHeaderCodec]") {
    DNSHeader original;

    original.id = 0xABCD;
    original.is_response = true;
    original.opcode = 5;
    original.authoritative_answer = true;
    original.truncated = true;
    original.recursion_desired = true;
    original.recursion_available = true;
    original.reserved_bit = true;
    original.authenticated_data = true;
    original.checking_disabled = true;
    original.response_code = 9;

    const auto encoded = dns_codec::encode_header(original);
    const auto decoded = dns_codec::decode_header(encoded);

    REQUIRE(decoded.id == original.id);
    REQUIRE(decoded.is_response == original.is_response);
    REQUIRE(decoded.opcode == original.opcode);
    REQUIRE(decoded.authoritative_answer == original.authoritative_answer);
    REQUIRE(decoded.truncated == original.truncated);
    REQUIRE(decoded.recursion_desired == original.recursion_desired);
    REQUIRE(decoded.recursion_available == original.recursion_available);
    REQUIRE(decoded.reserved_bit == original.reserved_bit);
    REQUIRE(decoded.authenticated_data == original.authenticated_data);
    REQUIRE(decoded.checking_disabled == original.checking_disabled);
    REQUIRE(decoded.response_code == original.response_code);
}

TEST_CASE("DNSHeaderCodec rejects packets shorter than 12 bytes", "[DNSHeaderCodec]") {
    const std::vector<std::uint8_t> packet(11, 0);

    REQUIRE_THROWS_AS(
        dns_codec::decode_header(packet),
        std::invalid_argument
    );
}
