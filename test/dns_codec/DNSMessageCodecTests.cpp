#include "dns_codec/DNSMessageCodec.hpp"
#include <catch2/catch_test_macros.hpp>
#include <stdexcept>
#include <cstdint>
#include <vector>

using namespace dns_codec;

TEST_CASE("DNSMessageCodec encodes a basic DNS query", "[DNSMessageCodec]")
{
    DNSMessage message;

    message.header.id = 0x1234;
    message.header.recursion_desired = true;

    message.questions.emplace_back(
        DNSName{"example.com"},
        DNSType::A,
        DNSClass::IN
    );

    const auto encoded = encode_message(message);

    const std::vector<std::uint8_t> expected{
        // Header
        0x12, 0x34, // ID
        0x01, 0x00, // Flags: RD
        0x00, 0x01, // QDCOUNT
        0x00, 0x00, // ANCOUNT
        0x00, 0x00, // NSCOUNT
        0x00, 0x00, // ARCOUNT

        // Question: example.com, A, IN
        7, 'e', 'x', 'a', 'm', 'p', 'l', 'e',
        3, 'c', 'o', 'm',
        0,
        0, 1,
        0, 1
    };

    REQUIRE(encoded == expected);
}

TEST_CASE("DNSMessageCodec decodes a basic DNS query", "[DNSMessageCodec]")
{
    const std::vector<std::uint8_t> packet{
        0x12, 0x34,
        0x01, 0x00,
        0x00, 0x01,
        0x00, 0x00,
        0x00, 0x00,
        0x00, 0x00,

        7, 'e', 'x', 'a', 'm', 'p', 'l', 'e',
        3, 'c', 'o', 'm',
        0,
        0, 1,
        0, 1
    };

    const auto decoded = decode_message(packet);

    REQUIRE(decoded.header.id == 0x1234);
    REQUIRE(decoded.header.recursion_desired);
    REQUIRE_FALSE(decoded.header.is_response);

    REQUIRE(decoded.questions.size() == 1);
    REQUIRE(decoded.questions[0].name == DNSName{"example.com"});
    REQUIRE(decoded.questions[0].type == DNSType::A);
    REQUIRE(decoded.questions[0].record_class == DNSClass::IN);

    REQUIRE(decoded.answers.empty());
    REQUIRE(decoded.authorities.empty());
    REQUIRE(decoded.additionals.empty());
}

TEST_CASE("DNSMessageCodec encodes all DNS message sections", "[DNSMessageCodec]")
{
    DNSMessage message;

    message.header.id = 0xBEEF;
    message.header.is_response = true;
    message.header.authoritative_answer = true;

    message.questions.emplace_back(
        DNSName{"example.com"},
        DNSType::A,
        DNSClass::IN
    );

    message.answers.push_back({
        DNSName{"example.com"},
        DNSType::A,
        DNSClass::IN,
        300,
        {192, 0, 2, 1}
    });

    message.authorities.push_back({
        DNSName{"example.com"},
        DNSType::NS,
        DNSClass::IN,
        3600,
        {1, 'n', 0}
    });

    message.additionals.push_back({
        DNSName{"ns"},
        DNSType::A,
        DNSClass::IN,
        300,
        {192, 0, 2, 53}
    });

    const auto encoded = encode_message(message);
    const auto decoded = decode_message(encoded);

    REQUIRE(decoded.header.id == 0xBEEF);
    REQUIRE(decoded.header.is_response);
    REQUIRE(decoded.header.authoritative_answer);

    REQUIRE(decoded.questions.size() == 1);
    REQUIRE(decoded.answers.size() == 1);
    REQUIRE(decoded.authorities.size() == 1);
    REQUIRE(decoded.additionals.size() == 1);

    REQUIRE(decoded.answers[0].name == DNSName{"example.com"});
    REQUIRE(decoded.answers[0].type == DNSType::A);
    REQUIRE(decoded.answers[0].ttl == 300);
    REQUIRE((decoded.answers[0].rdata == std::vector<std::uint8_t>{192, 0, 2, 1}));

    REQUIRE(decoded.authorities[0].type == DNSType::NS);
    REQUIRE((decoded.authorities[0].rdata == std::vector<std::uint8_t>{1, 'n', 0}));

    REQUIRE(decoded.additionals[0].name == DNSName{"ns"});
    REQUIRE((decoded.additionals[0].rdata == std::vector<std::uint8_t>{192, 0, 2, 53}));
}

TEST_CASE("DNSMessageCodec recalculates section counts when encoding", "[DNSMessageCodec]")
{
    DNSMessage message;

    // Deliberately incorrect values.
    message.header.question_count = 100;
    message.header.answer_count = 200;
    message.header.authority_count = 300;
    message.header.additional_count = 400;

    message.questions.emplace_back(
        DNSName{"example.com"},
        DNSType::AAAA,
        DNSClass::IN
    );

    const auto encoded = encode_message(message);
    const auto decoded = decode_message(encoded);

    REQUIRE(decoded.header.question_count == 1);
    REQUIRE(decoded.header.answer_count == 0);
    REQUIRE(decoded.header.authority_count == 0);
    REQUIRE(decoded.header.additional_count == 0);
}

TEST_CASE("DNSMessageCodec supports an empty DNS message", "[DNSMessageCodec]")
{
    DNSMessage message;

    message.header.id = 42;

    const auto encoded = encode_message(message);
    const auto decoded = decode_message(encoded);

    REQUIRE(encoded.size() == 12);
    REQUIRE(decoded.header.id == 42);

    REQUIRE(decoded.questions.empty());
    REQUIRE(decoded.answers.empty());
    REQUIRE(decoded.authorities.empty());
    REQUIRE(decoded.additionals.empty());
}

TEST_CASE("DNSMessageCodec rejects a packet shorter than the DNS header", "[DNSMessageCodec]")
{
    const std::vector<std::uint8_t> packet{
        0x12, 0x34, 0x01, 0x00
    };

    REQUIRE_THROWS_AS(decode_message(packet), std::invalid_argument);
}

TEST_CASE("DNSMessageCodec rejects a packet with a missing question", "[DNSMessageCodec]")
{
    const std::vector<std::uint8_t> packet{
        0x12, 0x34,
        0x01, 0x00,
        0x00, 0x01, // QDCOUNT = 1
        0x00, 0x00,
        0x00, 0x00,
        0x00, 0x00
        // Question is missing.
    };

    REQUIRE_THROWS_AS(decode_message(packet), std::invalid_argument);
}

TEST_CASE("DNSMessageCodec rejects a packet with a missing answer", "[DNSMessageCodec]")
{
    const std::vector<std::uint8_t> packet{
        0x12, 0x34,
        0x81, 0x80,
        0x00, 0x01, // QDCOUNT = 1
        0x00, 0x01, // ANCOUNT = 1
        0x00, 0x00,
        0x00, 0x00,

        // Question
        1, 'a', 0,
        0, 1,
        0, 1

        // Answer is missing.
    };

    REQUIRE_THROWS_AS(decode_message(packet), std::invalid_argument);
}

TEST_CASE("DNSMessageCodec rejects unexpected trailing bytes", "[DNSMessageCodec]")
{
    const std::vector<std::uint8_t> packet{
        0x12, 0x34,
        0x01, 0x00,
        0x00, 0x00,
        0x00, 0x00,
        0x00, 0x00,
        0x00, 0x00,

        // Unexpected trailing byte
        0xFF
    };

    REQUIRE_THROWS_AS(decode_message(packet), std::invalid_argument);
}