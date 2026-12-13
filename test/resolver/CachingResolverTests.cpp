#include "resolver/CachingResolver.hpp"
#include <catch2/catch_test_macros.hpp>
#include <stdexcept>
#include <cstdint>
#include <utility>
#include <vector>
#include <string>

namespace {

using namespace resolver;

class MockResolver final : public Resolver {
public:
    DNSMessage response;
    std::size_t call_count{0};

    void async_resolve(DNSMessage, CompletionHandler _handler) override
    {
        ++call_count;
        _handler(response);
    }
};

DNSQuestion make_question(const std::string& _name = "example.com", DNSType _type = DNSType::A)
{
    return DNSQuestion(
        DNSName(_name),
        _type,
        DNSClass::IN
    );
}

DNSMessage make_request(std::uint16_t _id = 1234)
{
    DNSMessage request;
    request.header.id = _id;
    request.header.recursion_desired = true;
    request.questions.push_back(make_question());

    return request;
}

DNSMessage make_response()
{
    DNSMessage response;
    response.header.id = 1234;
    response.header.is_response = true;
    response.header.recursion_available = true;
    response.questions.push_back(make_question());

    DNSResourceRecord answer{
        DNSName("example.com"),
        DNSType::A,
        DNSClass::IN,
        60,
        {203, 0, 113, 10}
    };

    response.answers.push_back(std::move(answer));

    return response;
}

}

TEST_CASE("CachingResolver forwards a cache miss to the wrapped resolver", "[resolver][caching-resolver]")
{
    DNSCache cache;
    MockResolver mock;
    mock.response = make_response();

    CachingResolver caching_resolver(mock, cache);

    DNSMessage received_response;
    bool callback_called = false;

    caching_resolver.async_resolve(
        make_request(),
        [&](DNSMessage _response) {
            received_response = std::move(_response);
            callback_called = true;
        }
    );

    REQUIRE(callback_called);
    REQUIRE(mock.call_count == 1);
    REQUIRE(received_response.answers.size() == 1);
    REQUIRE(cache.size() == 1);
}

TEST_CASE("CachingResolver serves a cache hit without calling the wrapped resolver", "[resolver][caching-resolver]")
{
    DNSCache cache;
    MockResolver mock;
    mock.response = make_response();

    CachingResolver caching_resolver(mock, cache);

    caching_resolver.async_resolve(
        make_request(100),
        [](DNSMessage) {}
    );

    REQUIRE(mock.call_count == 1);
    REQUIRE(cache.size() == 1);

    DNSMessage received_response;
    bool callback_called = false;

    caching_resolver.async_resolve(
        make_request(200),
        [&](DNSMessage _response) {
            received_response = std::move(_response);
            callback_called = true;
        }
    );

    REQUIRE(callback_called);
    REQUIRE(mock.call_count == 1);
    REQUIRE(received_response.header.id == 200);
    REQUIRE(received_response.answers.size() == 1);
}

TEST_CASE("CachingResolver preserves the request recursion desired flag on a cache hit", "[resolver][caching-resolver]")
{
    DNSCache cache;
    MockResolver mock;
    mock.response = make_response();

    CachingResolver caching_resolver(mock, cache);

    caching_resolver.async_resolve(
        make_request(100),
        [](DNSMessage) {}
    );

    DNSMessage second_request = make_request(200);
    second_request.header.recursion_desired = false;

    DNSMessage received_response;
    bool callback_called = false;

    caching_resolver.async_resolve(
        std::move(second_request),
        [&](DNSMessage _response) {
            received_response = std::move(_response);
            callback_called = true;
        }
    );

    REQUIRE(callback_called);
    REQUIRE(received_response.header.id == 200);
    REQUIRE_FALSE(received_response.header.recursion_desired);
    REQUIRE(mock.call_count == 1);
}

TEST_CASE("CachingResolver does not cache requests with multiple questions", "[resolver][caching-resolver]")
{
    DNSCache cache;
    MockResolver mock;
    mock.response = make_response();

    CachingResolver caching_resolver(mock, cache);

    DNSMessage request = make_request();
    request.questions.push_back(
        make_question("google.com", DNSType::A)
    );

    caching_resolver.async_resolve(
        request,
        [](DNSMessage) {}
    );

    REQUIRE(mock.call_count == 1);
    REQUIRE(cache.size() == 0);

    caching_resolver.async_resolve(
        request,
        [](DNSMessage) {}
    );

    REQUIRE(mock.call_count == 2);
    REQUIRE(cache.size() == 0);
}

TEST_CASE("CachingResolver rejects an empty completion handler", "[resolver][caching-resolver]")
{
    DNSCache cache;
    MockResolver mock;
    mock.response = make_response();

    CachingResolver caching_resolver(mock, cache);

    REQUIRE_THROWS_AS(
        caching_resolver.async_resolve(
            make_request(),
            {}
        ),
        std::invalid_argument
    );

    REQUIRE(mock.call_count == 0);
    REQUIRE(cache.size() == 0);
}

TEST_CASE("CachingResolver preserves the original question casing on a cache hit", "[resolver][caching-resolver]")
{
    DNSCache cache;
    MockResolver mock;
    mock.response = make_response();

    CachingResolver caching_resolver(mock, cache);

    // First request populates the cache.
    caching_resolver.async_resolve(
        make_request(100),
        [](DNSMessage) {}
    );

    REQUIRE(mock.call_count == 1);
    REQUIRE(cache.size() == 1);

    // Second request uses different letter casing.
    DNSMessage second_request = make_request(200);
    second_request.questions.front() = make_question("Example.COM");

    DNSMessage received_response;
    bool callback_called = false;

    caching_resolver.async_resolve(
        std::move(second_request),
        [&](DNSMessage _response) {
            received_response = std::move(_response);
            callback_called = true;
        }
    );

    REQUIRE(callback_called);
    REQUIRE(mock.call_count == 1);
    REQUIRE(received_response.header.id == 200);
    REQUIRE(received_response.questions.size() == 1);
    REQUIRE(
        received_response.questions.front().name.to_string()
        == "Example.COM"
    );
}

TEST_CASE("CachingResolver caches PTR responses", "[resolver][caching-resolver]")
{
    DNSCache cache;
    MockResolver mock;

    DNSMessage response;
    response.header.is_response = true;
    response.header.recursion_available = true;
    response.questions.push_back(
        make_question(
            "8.8.8.8.in-addr.arpa",
            DNSType::PTR
        )
    );

   const std::string ptr_target = "dns.google";

    DNSResourceRecord answer{
        DNSName("8.8.8.8.in-addr.arpa"),
        DNSType::PTR,
        DNSClass::IN,
        300,
        std::vector<std::uint8_t>(
            ptr_target.begin(),
            ptr_target.end()
        )
    };

    response.answers.push_back(std::move(answer));
    mock.response = std::move(response);

    CachingResolver caching_resolver(mock, cache);

    DNSMessage first_request;
    first_request.header.id = 100;
    first_request.questions.push_back(
        make_question(
            "8.8.8.8.in-addr.arpa",
            DNSType::PTR
        )
    );

    caching_resolver.async_resolve(
        std::move(first_request),
        [](DNSMessage) {}
    );

    REQUIRE(mock.call_count == 1);
    REQUIRE(cache.size() == 1);

    DNSMessage second_request;
    second_request.header.id = 200;
    second_request.questions.push_back(
        make_question(
            "8.8.8.8.in-addr.arpa",
            DNSType::PTR
        )
    );

    DNSMessage received_response;
    bool callback_called = false;

    caching_resolver.async_resolve(
        std::move(second_request),
        [&](DNSMessage response) {
            received_response = std::move(response);
            callback_called = true;
        }
    );

    REQUIRE(callback_called);
    REQUIRE(mock.call_count == 1);
    REQUIRE(received_response.header.id == 200);
    REQUIRE(received_response.answers.size() == 1);
    REQUIRE(received_response.answers.front().type == DNSType::PTR);
}