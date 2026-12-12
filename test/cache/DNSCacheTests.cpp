
#include "cache/DNSCache.hpp"
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <chrono>
#include <thread>
#include <vector>

namespace {

DNSQuestion make_question(const std::string& _name = "example.com", DNSType _type = DNSType::A) {
    return DNSQuestion(
        DNSName(_name),
        _type,
        DNSClass::IN
    );
}

DNSMessage make_response(const DNSQuestion& _question, std::uint32_t _ttl = 60) {
    DNSMessage response;

    response.header.is_response = true;
    response.header.response_code = 0;

    response.questions.push_back(_question);

    response.answers.push_back({
        _question.name,
        _question.type,
        _question.record_class,
        _ttl,
        {203, 0, 113, 10}
    });

    return response;
}

}

// ---------------------------------------------------------
// Basic cache operations
// ---------------------------------------------------------

TEST_CASE("DNSCache returns a cached response", "[dnscache]") {
    resolver::DNSCache cache;

    const auto question = make_question();
    const auto response = make_response(question);

    cache.put(question, response);

    const auto result = cache.get(question);

    REQUIRE(result.has_value());
    REQUIRE(result->header.is_response);
    REQUIRE(result->answers.size() == 1);
    REQUIRE(result->answers[0].rdata == std::vector<std::uint8_t>{203, 0, 113, 10});
}

TEST_CASE("DNSCache returns no value for a cache miss", "[dnscache]") {
    resolver::DNSCache cache;

    const auto question = make_question();

    const auto result = cache.get(question);

    REQUIRE_FALSE(result.has_value());
    REQUIRE(cache.size() == 0);
}

TEST_CASE("DNSCache distinguishes questions by name and type", "[dnscache]") {
    resolver::DNSCache cache;

    const auto a_question = make_question(
        "example.com",
        DNSType::A
    );

    const auto aaaa_question = make_question(
        "example.com",
        DNSType::AAAA
    );

    const auto other_question = make_question(
        "other.com",
        DNSType::A
    );

    cache.put(a_question, make_response(a_question));
    cache.put(aaaa_question, make_response(aaaa_question));

    REQUIRE(cache.get(a_question).has_value());
    REQUIRE(cache.get(aaaa_question).has_value());
    REQUIRE_FALSE(cache.get(other_question).has_value());

    REQUIRE(cache.size() == 2);
}

// ---------------------------------------------------------
// TTL
// ---------------------------------------------------------

TEST_CASE("DNSCache decreases TTL when retrieving a response", "[dnscache]") {
    resolver::DNSCache cache;

    const auto question = make_question();
    const auto response = make_response(question, 5);

    cache.put(question, response);

    std::this_thread::sleep_for(
        std::chrono::milliseconds(1100)
    );

    const auto result = cache.get(question);

    REQUIRE(result.has_value());
    REQUIRE(result->answers[0].ttl < 5);
    REQUIRE(result->answers[0].ttl > 0);
}

TEST_CASE("DNSCache does not return an expired response", "[dnscache]") {
    resolver::DNSCache cache;

    const auto question = make_question();
    const auto response = make_response(question, 1);

    cache.put(question, response);

    std::this_thread::sleep_for(
        std::chrono::milliseconds(1100)
    );

    const auto result = cache.get(question);

    REQUIRE_FALSE(result.has_value());
    REQUIRE(cache.size() == 0);
}

TEST_CASE("DNSCache removes expired entries", "[dnscache]") {
    resolver::DNSCache cache;

    const auto short_question = make_question(
        "short.example.com"
    );

    const auto long_question = make_question(
        "long.example.com"
    );

    cache.put(
        short_question,
        make_response(short_question, 1)
    );

    cache.put(
        long_question,
        make_response(long_question, 60)
    );

    std::this_thread::sleep_for(
        std::chrono::milliseconds(1100)
    );

    const auto removed_count = cache.remove_expired();

    REQUIRE(removed_count == 1);
    REQUIRE(cache.size() == 1);

    REQUIRE_FALSE(cache.get(short_question).has_value());
    REQUIRE(cache.get(long_question).has_value());
}

// ---------------------------------------------------------
// FIFO capacity policy
// ---------------------------------------------------------

TEST_CASE("DNSCache removes the oldest entry when full", "[dnscache]") {
    resolver::DNSCache cache(2);

    const auto first_question = make_question(
        "first.example.com"
    );

    const auto second_question = make_question(
        "second.example.com"
    );

    const auto third_question = make_question(
        "third.example.com"
    );

    cache.put(
        first_question,
        make_response(first_question)
    );

    std::this_thread::sleep_for(
        std::chrono::milliseconds(5)
    );

    cache.put(
        second_question,
        make_response(second_question)
    );

    std::this_thread::sleep_for(
        std::chrono::milliseconds(5)
    );

    cache.put(
        third_question,
        make_response(third_question)
    );

    REQUIRE(cache.size() == 2);

    REQUIRE_FALSE(cache.get(first_question).has_value());
    REQUIRE(cache.get(second_question).has_value());
    REQUIRE(cache.get(third_question).has_value());
}

TEST_CASE("DNSCache does not exceed its maximum capacity", "[dnscache]") {
    resolver::DNSCache cache(1);

    const auto first_question = make_question(
        "first.example.com"
    );

    const auto second_question = make_question(
        "second.example.com"
    );

    cache.put(
        first_question,
        make_response(first_question)
    );

    cache.put(
        second_question,
        make_response(second_question)
    );

    REQUIRE(cache.size() == 1);
    REQUIRE_FALSE(cache.get(first_question).has_value());
    REQUIRE(cache.get(second_question).has_value());
}

TEST_CASE("DNSCache with zero capacity stores no entries", "[dnscache]") {
    resolver::DNSCache cache(0);

    const auto question = make_question();

    cache.put(question, make_response(question));

    REQUIRE(cache.size() == 0);
    REQUIRE_FALSE(cache.get(question).has_value());
}

// ---------------------------------------------------------
// Invalid responses
// ---------------------------------------------------------

TEST_CASE("DNSCache does not store unsuccessful responses", "[dnscache]") {
    resolver::DNSCache cache;

    const auto question = make_question();

    auto response = make_response(question);
    response.header.response_code = 2;

    cache.put(question, response);

    REQUIRE(cache.size() == 0);
    REQUIRE_FALSE(cache.get(question).has_value());
}

TEST_CASE("DNSCache does not store responses without answers", "[dnscache]") {
    resolver::DNSCache cache;

    const auto question = make_question();

    auto response = make_response(question);
    response.answers.clear();

    cache.put(question, response);

    REQUIRE(cache.size() == 0);
}

TEST_CASE("DNSCache does not store responses for a different question", "[dnscache]") {
    resolver::DNSCache cache;

    const auto question = make_question("example.com");
    const auto different_question = make_question("other.com");

    const auto response = make_response(different_question);

    cache.put(question, response);

    REQUIRE(cache.size() == 0);
}

TEST_CASE("DNSCache does not store responses with zero TTL", "[dnscache]") {
    resolver::DNSCache cache;

    const auto question = make_question();

    cache.put(
        question,
        make_response(question, 0)
    );

    REQUIRE(cache.size() == 0);
}

// ---------------------------------------------------------
// Cache management
// ---------------------------------------------------------

TEST_CASE("DNSCache clear removes all entries", "[dnscache]") {
    resolver::DNSCache cache;

    const auto first_question = make_question("first.example.com");
    const auto second_question = make_question("second.example.com");

    cache.put(first_question, make_response(first_question));
    cache.put(second_question, make_response(second_question));

    REQUIRE(cache.size() == 2);

    cache.clear();

    REQUIRE(cache.size() == 0);
    REQUIRE_FALSE(cache.get(first_question).has_value());
    REQUIRE_FALSE(cache.get(second_question).has_value());
}

TEST_CASE("DNSCache updates an existing entry", "[dnscache]") {
    resolver::DNSCache cache;

    const auto question = make_question();

    auto first_response = make_response(question);
    first_response.answers[0].rdata = {203, 0, 113, 10};

    auto second_response = make_response(question);
    second_response.answers[0].rdata = {203, 0, 113, 20};

    cache.put(question, first_response);
    cache.put(question, second_response);

    const auto result = cache.get(question);

    REQUIRE(result.has_value());
    REQUIRE(cache.size() == 1);

    REQUIRE(result->answers[0].rdata ==
        std::vector<std::uint8_t>{203, 0, 113, 20});
}

TEST_CASE("DNSCache treats DNS names as case-insensitive", "[dnscache]") {
    resolver::DNSCache cache;

    const auto original_question = make_question("Example.COM");
    const auto lowercase_question = make_question("example.com");

    cache.put(
        original_question,
        make_response(original_question)
    );

    const auto result = cache.get(lowercase_question);

    REQUIRE(result.has_value());
    REQUIRE(result->answers.size() == 1);
    REQUIRE(cache.size() == 1);

    cache.clear();

    cache.put(
        lowercase_question,
        make_response(lowercase_question)
    );

    const auto reverse_result = cache.get(original_question);

    REQUIRE(reverse_result.has_value());
    REQUIRE(reverse_result->answers.size() == 1);
    REQUIRE(cache.size() == 1);
}

TEST_CASE("DNSCache distinguishes questions by DNS class", "[dnscache]") {
    resolver::DNSCache cache;

    const DNSQuestion in_question(
        DNSName("example.com"),
        DNSType::A,
        DNSClass::IN
    );

    const DNSQuestion ch_question(
        DNSName("example.com"),
        DNSType::A,
        DNSClass::CH
    );

    cache.put(
        in_question,
        make_response(in_question)
    );

    REQUIRE(cache.get(in_question).has_value());
    REQUIRE_FALSE(cache.get(ch_question).has_value());
    REQUIRE(cache.size() == 1);
}
