#include "dns_protocol/DNSHeader.hpp"
#include <catch2/catch_test_macros.hpp>
#include <type_traits>
#include <cstdint>

TEST_CASE("DNSHeader fields use the expected integer widths", "[DNSHeader]") {
    STATIC_REQUIRE(
        std::is_same_v<decltype(DNSHeader::id), std::uint16_t>
    );

    STATIC_REQUIRE(
        std::is_same_v<decltype(DNSHeader::opcode), std::uint8_t>
    );

    STATIC_REQUIRE(
        std::is_same_v<decltype(DNSHeader::response_code), std::uint8_t>
    );

    STATIC_REQUIRE(
        std::is_same_v<decltype(DNSHeader::question_count), std::uint16_t>
    );

    STATIC_REQUIRE(
        std::is_same_v<decltype(DNSHeader::answer_count), std::uint16_t>
    );

    STATIC_REQUIRE(
        std::is_same_v<decltype(DNSHeader::authority_count), std::uint16_t>
    );

    STATIC_REQUIRE(
        std::is_same_v<decltype(DNSHeader::additional_count), std::uint16_t>
    );
}

TEST_CASE("DNSHeader has correct default values", "[DNSHeader]") {
    const DNSHeader header{};

    REQUIRE(header.id == 0);

    REQUIRE_FALSE(header.is_response);
    REQUIRE(header.opcode == 0);
    REQUIRE_FALSE(header.authoritative_answer);
    REQUIRE_FALSE(header.truncated);
    REQUIRE_FALSE(header.recursion_desired);
    REQUIRE_FALSE(header.recursion_available);
    REQUIRE_FALSE(header.reserved_bit);
    REQUIRE_FALSE(header.authenticated_data);
    REQUIRE_FALSE(header.checking_disabled);
    REQUIRE(header.response_code == 0);

    REQUIRE(header.question_count == 0);
    REQUIRE(header.answer_count == 0);
    REQUIRE(header.authority_count == 0);
    REQUIRE(header.additional_count == 0);
}

TEST_CASE("DNSHeader can represent a DNS query", "[DNSHeader]") {
    DNSHeader header{};

    header.id = 0x1234;
    header.recursion_desired = true;
    header.question_count = 1;

    REQUIRE(header.id == 0x1234);
    REQUIRE_FALSE(header.is_response);
    REQUIRE(header.recursion_desired);
    REQUIRE(header.question_count == 1);
}

TEST_CASE("DNSHeader can represent a DNS response", "[DNSHeader]") {
    DNSHeader header{};

    header.id = 0x1234;
    header.is_response = true;
    header.recursion_desired = true;
    header.recursion_available = true;
    header.question_count = 1;
    header.answer_count = 2;

    REQUIRE(header.id == 0x1234);
    REQUIRE(header.is_response);
    REQUIRE(header.recursion_desired);
    REQUIRE(header.recursion_available);
    REQUIRE(header.question_count == 1);
    REQUIRE(header.answer_count == 2);
}

TEST_CASE("DNSHeader preserves flag and response code values", "[DNSHeader]") {
    DNSHeader header{};

    header.opcode = 5;
    header.response_code = 3;
    header.authoritative_answer = true;
    header.truncated = true;
    header.authenticated_data = true;
    header.checking_disabled = true;

    REQUIRE(header.opcode == 5);
    REQUIRE(header.response_code == 3);
    REQUIRE(header.authoritative_answer);
    REQUIRE(header.truncated);
    REQUIRE(header.authenticated_data);
    REQUIRE(header.checking_disabled);
}
