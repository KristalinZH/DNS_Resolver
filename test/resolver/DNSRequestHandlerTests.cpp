#include "resolver/DNSRequestHandler.hpp"
#include <catch2/catch_test_macros.hpp>
#include <stdexcept>
#include <cstdint>
#include <utility>

namespace {

DNSMessage make_valid_query() {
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

class MockResolver final : public resolver::Resolver {
public:
    DNSMessage received_request;
    CompletionHandler completion;

    bool should_throw{false};
    int resolve_calls{0};

    void async_resolve(
        DNSMessage _request,
        CompletionHandler _handler
    ) override {
        ++resolve_calls;

        if (should_throw) {
            throw std::runtime_error("Resolver failed.");
        }

        received_request = std::move(_request);
        completion = std::move(_handler);
    }

    void complete(DNSMessage _response) {
        REQUIRE(static_cast<bool>(completion));

        auto callback = std::move(completion);
        callback(std::move(_response));
    }
};

}

TEST_CASE("DNSRequestHandler forwards valid queries to the resolver", "[resolver][request-handler]") {
    MockResolver mock_resolver;
    resolver::DNSRequestHandler handler(mock_resolver);

    bool callback_called = false;

    handler.async_handle(
        make_valid_query(),
        [&callback_called](DNSMessage) {
            callback_called = true;
        }
    );

    REQUIRE(mock_resolver.resolve_calls == 1);
    REQUIRE_FALSE(callback_called);

    REQUIRE(mock_resolver.received_request.header.id == 0x1234);
    REQUIRE(mock_resolver.received_request.questions.size() == 1);
    REQUIRE(
        mock_resolver.received_request.questions[0].name ==
        DNSName("example.com")
    );
}

TEST_CASE("DNSRequestHandler forwards the resolver response to the callback", "[resolver][request-handler]") {
    MockResolver mock_resolver;
    resolver::DNSRequestHandler handler(mock_resolver);

    bool callback_called = false;

    handler.async_handle(
        make_valid_query(),
        [&callback_called](DNSMessage _response) {
            callback_called = true;

            REQUIRE(_response.header.is_response);
            REQUIRE(_response.header.id == 0x1234);
            REQUIRE(_response.header.response_code == 0);
        }
    );

    DNSMessage response;
    response.header.id = 0x1234;
    response.header.is_response = true;
    response.header.response_code = 0;

    mock_resolver.complete(std::move(response));

    REQUIRE(callback_called);
}

TEST_CASE("DNSRequestHandler rejects DNS responses as requests", "[resolver][request-handler]") {
    MockResolver mock_resolver;
    resolver::DNSRequestHandler handler(mock_resolver);

    auto request = make_valid_query();
    request.header.is_response = true;

    bool callback_called = false;

    handler.async_handle(
        std::move(request),
        [&callback_called](DNSMessage _response) {
            callback_called = true;

            REQUIRE(_response.header.is_response);
            REQUIRE(_response.header.response_code == 1);
            REQUIRE(_response.header.recursion_available);
        }
    );

    REQUIRE(callback_called);
    REQUIRE(mock_resolver.resolve_calls == 0);
}

TEST_CASE("DNSRequestHandler rejects unsupported opcodes", "[resolver][request-handler]") {
    MockResolver mock_resolver;
    resolver::DNSRequestHandler handler(mock_resolver);

    auto request = make_valid_query();
    request.header.opcode = 2;

    bool callback_called = false;

    handler.async_handle(
        std::move(request),
        [&callback_called](DNSMessage _response) {
            callback_called = true;

            REQUIRE(_response.header.is_response);
            REQUIRE(_response.header.opcode == 2);
            REQUIRE(_response.header.response_code == 4);
        }
    );

    REQUIRE(callback_called);
    REQUIRE(mock_resolver.resolve_calls == 0);
}

TEST_CASE("DNSRequestHandler rejects queries without questions", "[resolver][request-handler]") {
    MockResolver mock_resolver;
    resolver::DNSRequestHandler handler(mock_resolver);

    auto request = make_valid_query();
    request.questions.clear();

    bool callback_called = false;

    handler.async_handle(
        std::move(request),
        [&callback_called](DNSMessage _response) {
            callback_called = true;

            REQUIRE(_response.header.response_code == 1);
        }
    );

    REQUIRE(callback_called);
    REQUIRE(mock_resolver.resolve_calls == 0);
}

TEST_CASE("DNSRequestHandler rejects multiple questions", "[resolver][request-handler]") {
    MockResolver mock_resolver;
    resolver::DNSRequestHandler handler(mock_resolver);

    auto request = make_valid_query();

    request.questions.emplace_back(
        DNSName("example.org"),
        DNSType::AAAA,
        DNSClass::IN
    );

    bool callback_called = false;

    handler.async_handle(
        std::move(request),
        [&callback_called](DNSMessage _response) {
            callback_called = true;

            REQUIRE(_response.header.response_code == 1);
        }
    );

    REQUIRE(callback_called);
    REQUIRE(mock_resolver.resolve_calls == 0);
}

TEST_CASE("DNSRequestHandler rejects requests with the reserved bit set", "[resolver][request-handler]") {
    MockResolver mock_resolver;
    resolver::DNSRequestHandler handler(mock_resolver);

    auto request = make_valid_query();
    request.header.reserved_bit = true;

    bool callback_called = false;

    handler.async_handle(
        std::move(request),
        [&callback_called](DNSMessage _response) {
            callback_called = true;

            REQUIRE(_response.header.response_code == 1);
        }
    );

    REQUIRE(callback_called);
    REQUIRE(mock_resolver.resolve_calls == 0);
}

TEST_CASE("DNSRequestHandler returns SERVFAIL when the resolver throws", "[resolver][request-handler]") {
    MockResolver mock_resolver;
    mock_resolver.should_throw = true;

    resolver::DNSRequestHandler handler(mock_resolver);

    bool callback_called = false;

    handler.async_handle(
        make_valid_query(),
        [&callback_called](DNSMessage _response) {
            callback_called = true;

            REQUIRE(_response.header.is_response);
            REQUIRE(_response.header.id == 0x1234);
            REQUIRE(_response.header.response_code == 2);
            REQUIRE(_response.header.recursion_available);
        }
    );

    REQUIRE(callback_called);
    REQUIRE(mock_resolver.resolve_calls == 1);
}

TEST_CASE("DNSRequestHandler rejects an empty completion handler", "[resolver][request-handler]") {
    MockResolver mock_resolver;
    resolver::DNSRequestHandler handler(mock_resolver);

    REQUIRE_THROWS_AS(
        handler.async_handle(make_valid_query(), {}),
        std::invalid_argument
    );

    REQUIRE(mock_resolver.resolve_calls == 0);
}

TEST_CASE("DNSRequestHandler preserves the recursion desired flag", "[resolver][request-handler]") {
    MockResolver mock_resolver;
    resolver::DNSRequestHandler handler(mock_resolver);

    auto request = make_valid_query();
    request.header.recursion_desired = false;

    handler.async_handle(
        std::move(request),
        [](DNSMessage) {}
    );

    REQUIRE_FALSE(
        mock_resolver.received_request.header.recursion_desired
    );
}
