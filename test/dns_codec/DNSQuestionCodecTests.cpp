#include "dns_codec/DNSQuestionCodec.hpp"
#include <catch2/catch_test_macros.hpp>
#include <stdexcept>
#include <cstdint>
#include <vector>

TEST_CASE("DNSQuestionCodec encodes an A record question", "[DNSQuestionCodec]") {
    const DNSQuestion question{
        DNSName{"example.com"},
        DNSType::A,
        DNSClass::IN
    };

    const std::vector<std::uint8_t> expected{
        7, 'e', 'x', 'a', 'm', 'p', 'l', 'e',
        3, 'c', 'o', 'm',
        0,
        0, 1,
        0, 1
    };

    REQUIRE(dns_codec::encode_question(question) == expected);
}

TEST_CASE("DNSQuestionCodec encodes an AAAA question", "[DNSQuestionCodec]") {
    const DNSQuestion question{
        DNSName{"example.com"},
        DNSType::AAAA,
        DNSClass::IN
    };

    const auto encoded = dns_codec::encode_question(question);

    REQUIRE(encoded[encoded.size() - 4] == 0);
    REQUIRE(encoded[encoded.size() - 3] == 28);
    REQUIRE(encoded[encoded.size() - 2] == 0);
    REQUIRE(encoded[encoded.size() - 1] == 1);
}

TEST_CASE("DNSQuestionCodec decodes an A record question", "[DNSQuestionCodec]") {
    const std::vector<std::uint8_t> packet{
        7, 'e', 'x', 'a', 'm', 'p', 'l', 'e',
        3, 'c', 'o', 'm',
        0,
        0, 1,
        0, 1
    };

    const auto decoded = dns_codec::decode_question(packet, 0);

    REQUIRE(decoded.question.name == DNSName{"example.com"});
    REQUIRE(decoded.question.type == DNSType::A);
    REQUIRE(decoded.question.record_class == DNSClass::IN);
    REQUIRE(decoded.next_offset == packet.size());
}

TEST_CASE("DNSQuestionCodec decodes a question at a non-zero offset", "[DNSQuestionCodec]") {
    const std::vector<std::uint8_t> packet{
        0xAA, 0xBB,
        3, 'w', 'w', 'w',
        0,
        0, 1,
        0, 1
    };

    const auto decoded = dns_codec::decode_question(packet, 2);

    REQUIRE(decoded.question.name == DNSName{"www"});
    REQUIRE(decoded.question.type == DNSType::A);
    REQUIRE(decoded.next_offset == packet.size());
}

TEST_CASE("DNSQuestionCodec supports unknown record types", "[DNSQuestionCodec]") {
    const std::vector<std::uint8_t> packet{
        3, 'f', 'o', 'o',
        0,
        0xFD, 0xE8,
        0, 1
    };

    const auto decoded = dns_codec::decode_question(packet, 0);

    REQUIRE(
        static_cast<std::uint16_t>(decoded.question.type) == 65000
    );
}

TEST_CASE("DNSQuestionCodec rejects a truncated question", "[DNSQuestionCodec]") {
    const std::vector<std::uint8_t> packet{
        3, 'w', 'w', 'w',
        0,
        0, 1,
        0
    };

    REQUIRE_THROWS_AS(
        dns_codec::decode_question(packet, 0),
        std::invalid_argument
    );
}

TEST_CASE("DNSQuestionCodec supports compressed question names", "[DNSQuestionCodec][Compression]") {
    const std::vector<std::uint8_t> packet{
        3, 'w', 'w', 'w',
        7, 'e', 'x', 'a', 'm', 'p', 'l', 'e',
        3, 'c', 'o', 'm',
        0,

        0xC0, 0x00,
        0, 1,
        0, 1
    };

    const auto decoded = dns_codec::decode_question(packet, 17);

    REQUIRE(decoded.question.name == DNSName{"www.example.com"});
    REQUIRE(decoded.question.type == DNSType::A);
    REQUIRE(decoded.question.record_class == DNSClass::IN);
    REQUIRE(decoded.next_offset == 23);
}

TEST_CASE("DNSQuestionCodec preserves unknown classes", "[DNSQuestionCodec]") {
    const std::vector<std::uint8_t> packet{
        3, 'f', 'o', 'o',
        0,
        0, 1,
        0x12, 0x34
    };

    const auto decoded = dns_codec::decode_question(packet, 0);

    REQUIRE(
        static_cast<std::uint16_t>(decoded.question.record_class) == 0x1234
    );
}
