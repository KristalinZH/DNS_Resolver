#include "resolver/DNSRequestHandler.hpp"
#include <catch2/catch_test_macros.hpp>
#include <cstdint>

namespace {

DNSMessage make_valid_query()
{
    DNSMessage request;

    request.header.id = 0x1234;
    request.header.is_response = false;
    request.header.opcode = 0;
    request.header.recursion_desired = true;

    request.questions.emplace_back(
        DNSName("example.com"),
        DNSType::A,
        DNSClass::IN
    );

    return request;
}

}

TEST_CASE("DNSRequestHandler creates a successful basic response", "[resolver][request-handler]")
{
    resolver::DNSRequestHandler handler;

    const auto request = make_valid_query();
    const auto response = handler.handle(request);

    REQUIRE(response.header.id == 0x1234);
    REQUIRE(response.header.is_response);
    REQUIRE(response.header.response_code == 0);

    REQUIRE(response.questions.size() == 1);
    REQUIRE(response.questions[0].name == DNSName("example.com"));

    REQUIRE(response.answers.empty());
    REQUIRE(response.authorities.empty());
    REQUIRE(response.additionals.empty());
}

TEST_CASE("DNSRequestHandler preserves the transaction ID", "[resolver][request-handler]")
{
    resolver::DNSRequestHandler handler;

    auto request = make_valid_query();
    request.header.id = 0xBEEF;

    const auto response = handler.handle(request);

    REQUIRE(response.header.id == 0xBEEF);
}

TEST_CASE("DNSRequestHandler rejects DNS responses as requests", "[resolver][request-handler]")
{
    resolver::DNSRequestHandler handler;

    auto request = make_valid_query();
    request.header.is_response = true;

    const auto response = handler.handle(request);

    REQUIRE(response.header.is_response);
    REQUIRE(response.header.response_code == 1);
}

TEST_CASE("DNSRequestHandler rejects unsupported opcodes", "[resolver][request-handler]")
{
    resolver::DNSRequestHandler handler;

    auto request = make_valid_query();
    request.header.opcode = 2;

    const auto response = handler.handle(request);

    REQUIRE(response.header.is_response);
    REQUIRE(response.header.opcode == 2);
    REQUIRE(response.header.response_code == 4);
}

TEST_CASE("DNSRequestHandler rejects queries without questions", "[resolver][request-handler]")
{
    resolver::DNSRequestHandler handler;

    auto request = make_valid_query();
    request.questions.clear();

    const auto response = handler.handle(request);

    REQUIRE(response.header.response_code == 1);
}

TEST_CASE("DNSRequestHandler rejects multiple questions", "[resolver][request-handler]")
{
    resolver::DNSRequestHandler handler;

    auto request = make_valid_query();

    request.questions.emplace_back(
        DNSName("example.org"),
        DNSType::AAAA,
        DNSClass::IN
    );

    const auto response = handler.handle(request);

    REQUIRE(response.header.response_code == 1);
}

TEST_CASE("DNSRequestHandler does not advertise recursion", "[resolver][request-handler]")
{
    resolver::DNSRequestHandler handler;

    const auto response = handler.handle(make_valid_query());

    REQUIRE_FALSE(response.header.recursion_available);
}

TEST_CASE("DNSRequestHandler preserves the recursion desired flag", "[resolver][request-handler]")
{
    resolver::DNSRequestHandler handler;

    auto request = make_valid_query();
    request.header.recursion_desired = true;

    const auto response = handler.handle(request);

    REQUIRE(response.header.recursion_desired);
    REQUIRE_FALSE(response.header.recursion_available);
}