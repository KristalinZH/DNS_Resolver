#include "dns_protocol/DNSQuestion.hpp"
#include <catch2/catch_test_macros.hpp>


TEST_CASE("DNSQuestion stores the provided values", "[DNSQuestion]") {
    DNSQuestion question{
        DNSName{"example.com"},
        DNSType::A,
        DNSClass::IN
    };

    REQUIRE(question.name == DNSName{"example.com"});
    REQUIRE(question.type == DNSType::A);
    REQUIRE(question.record_class == DNSClass::IN);
}

TEST_CASE("DNSQuestion supports different record types", "[DNSQuestion]") {
    DNSQuestion aaaa_question{
        DNSName{"google.com"},
        DNSType::AAAA,
        DNSClass::IN
    };

    DNSQuestion mx_question{
        DNSName{"example.com"},
        DNSType::MX,
        DNSClass::IN
    };

    REQUIRE(aaaa_question.type == DNSType::AAAA);
    REQUIRE(mx_question.type == DNSType::MX);
}

TEST_CASE("DNSQuestion supports different DNS classes", "[DNSQuestion]") {
    DNSQuestion internet_question{
        DNSName{"example.com"},
        DNSType::A,
        DNSClass::IN
    };

    DNSQuestion chaos_question{
        DNSName{"example.com"},
        DNSType::A,
        DNSClass::CH
    };

    REQUIRE(internet_question.record_class == DNSClass::IN);
    REQUIRE(chaos_question.record_class == DNSClass::CH);
}

TEST_CASE("DNSQuestion can be constructed from a temporary DNSName",
          "[DNSQuestion]") {
    DNSQuestion question{
        DNSName{"sub.example.com"},
        DNSType::AAAA,
        DNSClass::IN
    };

    REQUIRE(question.name == DNSName{"sub.example.com"});
    REQUIRE(question.type == DNSType::AAAA);
}
