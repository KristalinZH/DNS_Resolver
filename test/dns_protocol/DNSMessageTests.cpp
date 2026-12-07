#include "dns_protocol/DNSMessage.hpp"
#include <catch2/catch_test_macros.hpp>

TEST_CASE("DNSMessage has empty sections by default", "[DNSMessage]") {
    DNSMessage message;

    REQUIRE(message.questions.empty());
    REQUIRE(message.answers.empty());
    REQUIRE(message.authorities.empty());
    REQUIRE(message.additionals.empty());

    REQUIRE(message.header.id == 0);
    REQUIRE_FALSE(message.header.is_response);
}

TEST_CASE("DNSMessage stores a DNS question", "[DNSMessage]") {
    DNSMessage message;

    message.questions.emplace_back(
        DNSName{"example.com"},
        DNSType::A,
        DNSClass::IN
    );

    REQUIRE(message.questions.size() == 1);
    REQUIRE(message.questions[0].name == DNSName{"example.com"});
    REQUIRE(message.questions[0].type == DNSType::A);
}

TEST_CASE("DNSMessage stores records in all response sections", "[DNSMessage]") {
    DNSMessage message;

    message.answers.push_back({
        DNSName{"example.com"},
        DNSType::A,
        DNSClass::IN,
        300,
        {93, 184, 216, 34}
    });

    message.authorities.push_back({
        DNSName{"example.com"},
        DNSType::NS,
        DNSClass::IN,
        3600,
        {2, 'n', 's', 0}
    });

    message.additionals.push_back({
        DNSName{"ns1.example.com"},
        DNSType::A,
        DNSClass::IN,
        300,
        {192, 0, 2, 1}
    });

    REQUIRE(message.answers.size() == 1);
    REQUIRE(message.authorities.size() == 1);
    REQUIRE(message.additionals.size() == 1);

    REQUIRE(message.answers[0].type == DNSType::A);
    REQUIRE(message.authorities[0].type == DNSType::NS);
    REQUIRE(message.additionals[0].type == DNSType::A);
}

TEST_CASE("DNSMessage supports multiple questions and answers", "[DNSMessage]") {
    DNSMessage message;

    message.questions.emplace_back(
        DNSName{"example.com"},
        DNSType::A,
        DNSClass::IN
    );

    message.questions.emplace_back(
        DNSName{"example.com"},
        DNSType::AAAA,
        DNSClass::IN
    );

    message.answers.push_back({
        DNSName{"example.com"},
        DNSType::A,
        DNSClass::IN,
        300,
        {93, 184, 216, 34}
    });

    REQUIRE(message.questions.size() == 2);
    REQUIRE(message.answers.size() == 1);
}
