#include "resolver/forwarding/ForwardingResolver.hpp"
#include "dns_codec/DNSMessageCodec.hpp"
#include <catch2/catch_test_macros.hpp>
#include <stdexcept>
#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

namespace {

class MockUpstreamTransport final : public resolver::UpstreamTransport {
public:
    resolver::DNSUpstreamEndpoint destination;
    std::vector<std::uint8_t> query;
    CompletionHandler completion;
    std::size_t call_count{0};
    bool throw_on_query{false};

    resolver::UpstreamRequestId async_query(
        const resolver::DNSUpstreamEndpoint& _destination,
        std::vector<std::uint8_t> _query,
        CompletionHandler _handler
    ) override {
        if (throw_on_query) {
            throw std::runtime_error("Simulated transport error.");
        }
        destination = _destination;
        query = std::move(_query);
        completion = std::move(_handler);
        ++call_count;

        return 1;
    }

    void respond(resolver::UpstreamResult _result) {
        REQUIRE(static_cast<bool>(completion));

        auto handler = std::move(completion);
        handler(std::move(_result));
    }

    void respond_twice(resolver::UpstreamResult _result) {
        REQUIRE(static_cast<bool>(completion));

        auto handler = completion;

        handler(_result);
        handler(std::move(_result));
    }
};

DNSMessage make_request(std::uint16_t _id = 0x1234, bool _recursion_desired = true) {
    DNSMessage request;

    request.header.id = _id;
    request.header.recursion_desired = _recursion_desired;

    request.questions.emplace_back(
        DNSName("example.com"),
        DNSType::A,
        DNSClass::IN
    );

    return request;
}

DNSMessage make_response(
    const DNSMessage& _request,
    std::uint8_t _response_code = 0
) {
    DNSMessage response;

    response.header.id = _request.header.id;
    response.header.is_response = true;
    response.header.opcode = _request.header.opcode;
    response.header.recursion_desired =
        _request.header.recursion_desired;
    response.header.recursion_available = true;
    response.header.response_code = _response_code;

    response.questions = _request.questions;

    return response;
}

resolver::UpstreamResult make_success(const DNSMessage& _response) {
    return {
        resolver::UpstreamStatus::success,
        dns_codec::encode_message(_response)
    };
}

}

TEST_CASE("ForwardingResolver forwards DNS requests to the configured upstream", "[forwardingresolver]") {
    MockUpstreamTransport transport;

    resolver::DNSUpstreamEndpoint upstream{
        "8.8.8.8",
        53
    };

    resolver::ForwardingResolver resolver(transport, upstream);

    auto request = make_request();

    bool completed = false;
    DNSMessage received_response;

    resolver.async_resolve(
        request,
        [&](DNSMessage _response) {
            completed = true;
            received_response = std::move(_response);
        }
    );

    REQUIRE(transport.call_count == 1);
    REQUIRE(transport.destination.address == "8.8.8.8");
    REQUIRE(transport.destination.port == 53);

    REQUIRE_FALSE(completed);

    // The upstream transport must receive a valid DNS query.
    const auto forwarded_request =
        dns_codec::decode_message(transport.query);

    REQUIRE_FALSE(forwarded_request.header.is_response);
    REQUIRE(forwarded_request.header.recursion_desired);

    // ForwardingResolver preserves the ID.
    // UDPUpstreamTransport is responsible for assigning a new upstream ID.
    REQUIRE(forwarded_request.header.id == request.header.id);
}

TEST_CASE("ForwardingResolver restores the original transaction ID", "[forwardingresolver]") {
    MockUpstreamTransport transport;

    resolver::ForwardingResolver resolver(
        transport,
        {"8.8.8.8", 53}
    );

    auto request = make_request(0x4321);

    bool completed = false;
    DNSMessage received_response;

    resolver.async_resolve(
        request,
        [&](DNSMessage _response) {
            completed = true;
            received_response = std::move(_response);
        }
    );

    auto upstream_response = make_response(request);

    // Simulate the transaction ID assigned by UDPUpstreamTransport.
    upstream_response.header.id = 0x9876;

    transport.respond(make_success(upstream_response));

    REQUIRE(completed);
    REQUIRE(received_response.header.id == 0x4321);
    REQUIRE(received_response.header.is_response);
}

TEST_CASE("ForwardingResolver preserves the client's RD flag", "[forwardingresolver]") {
    MockUpstreamTransport transport;

    resolver::ForwardingResolver resolver(
        transport,
        {"1.1.1.1", 53}
    );

    SECTION("RD is set") {
        auto request = make_request(0x1001, true);

        resolver.async_resolve(
            request,
            [](DNSMessage) {}
        );

        const auto forwarded =
            dns_codec::decode_message(transport.query);

        REQUIRE(forwarded.header.recursion_desired);
    }

    SECTION("RD is not set") {
        auto request = make_request(0x1002, false);

        resolver.async_resolve(
            request,
            [](DNSMessage) {}
        );

        const auto forwarded =
            dns_codec::decode_message(transport.query);

        REQUIRE_FALSE(forwarded.header.recursion_desired);
    }
}

TEST_CASE("ForwardingResolver preserves NXDOMAIN responses", "[forwardingresolver]") {
    MockUpstreamTransport transport;

    resolver::ForwardingResolver resolver(
        transport,
        {"8.8.8.8", 53}
    );

    auto request = make_request();

    bool completed = false;
    DNSMessage received_response;

    resolver.async_resolve(
        request,
        [&](DNSMessage _response) {
            completed = true;
            received_response = std::move(_response);
        }
    );

    constexpr std::uint8_t RCODE_NXDOMAIN = 3;

    auto upstream_response = make_response(
        request,
        RCODE_NXDOMAIN
    );

    transport.respond(make_success(upstream_response));

    REQUIRE(completed);
    REQUIRE(
        received_response.header.response_code == RCODE_NXDOMAIN
    );
}

TEST_CASE("ForwardingResolver returns SERVFAIL on upstream errors", "[forwardingresolver]") {
    MockUpstreamTransport transport;

    resolver::ForwardingResolver resolver(
        transport,
        {"8.8.8.8", 53}
    );

    SECTION("Timeout") {
        auto request = make_request();

        bool completed = false;
        DNSMessage received_response;

        resolver.async_resolve(
            request,
            [&](DNSMessage _response) {
                completed = true;
                received_response = std::move(_response);
            }
        );

        transport.respond({
            resolver::UpstreamStatus::timeout,
            {}
        });

        REQUIRE(completed);
        REQUIRE(received_response.header.is_response);
        REQUIRE(received_response.header.response_code == 2);
    }

    SECTION("Network error") {
        auto request = make_request();

        bool completed = false;
        DNSMessage received_response;

        resolver.async_resolve(
            request,
            [&](DNSMessage _response) {
                completed = true;
                received_response = std::move(_response);
            }
        );

        transport.respond({
            resolver::UpstreamStatus::network_error,
            {}
        });

        REQUIRE(completed);
        REQUIRE(received_response.header.response_code == 2);
    }

    SECTION("Invalid response") {
        auto request = make_request();

        bool completed = false;
        DNSMessage received_response;

        resolver.async_resolve(
            request,
            [&](DNSMessage _response) {
                completed = true;
                received_response = std::move(_response);
            }
        );

        transport.respond({
            resolver::UpstreamStatus::invalid_response,
            {}
        });

        REQUIRE(completed);
        REQUIRE(received_response.header.response_code == 2);
    }
}

TEST_CASE("ForwardingResolver rejects malformed DNS packets", "[forwardingresolver]") {
    MockUpstreamTransport transport;

    resolver::ForwardingResolver resolver(
        transport,
        {"8.8.8.8", 53}
    );

    auto request = make_request();

    bool completed = false;
    DNSMessage received_response;

    resolver.async_resolve(
        request,
        [&](DNSMessage _response) {
            completed = true;
            received_response = std::move(_response);
        }
    );

    transport.respond({
        resolver::UpstreamStatus::success,
        {0x12, 0x34}
    });

    REQUIRE(completed);
    REQUIRE(received_response.header.response_code == 2);
}

TEST_CASE("ForwardingResolver rejects responses with a different question", "[forwardingresolver]") {
    MockUpstreamTransport transport;

    resolver::ForwardingResolver resolver(
        transport,
        {"8.8.8.8", 53}
    );

    auto request = make_request();

    bool completed = false;
    DNSMessage received_response;

    resolver.async_resolve(
        request,
        [&](DNSMessage _response) {
            completed = true;
            received_response = std::move(_response);
        }
    );

    auto upstream_response = make_response(request);

    upstream_response.questions.clear();
    upstream_response.questions.emplace_back(
        DNSName("different.com"),
        DNSType::A,
        DNSClass::IN
    );

    transport.respond(make_success(upstream_response));

    REQUIRE(completed);
    REQUIRE(received_response.header.response_code == 2);
}

TEST_CASE("ForwardingResolver rejects an empty completion handler", "[forwardingresolver]") {
    MockUpstreamTransport transport;

    resolver::ForwardingResolver resolver(
        transport,
        {"8.8.8.8", 53}
    );

    REQUIRE_THROWS_AS(
        resolver.async_resolve(make_request(), {}),
        std::invalid_argument
    );

    REQUIRE(transport.call_count == 0);
}

TEST_CASE("ForwardingResolver returns SERVFAIL when transport throws synchronously", "[forwardingresolver]") {
    MockUpstreamTransport transport;
    transport.throw_on_query = true;

    resolver::ForwardingResolver resolver(
        transport,
        {"8.8.8.8", 53}
    );

    bool completed = false;
    DNSMessage received_response;

    resolver.async_resolve(
        make_request(),
        [&](DNSMessage _response) {
            completed = true;
            received_response = std::move(_response);
        }
    );

    REQUIRE(completed);
    REQUIRE(received_response.header.is_response);
    REQUIRE(received_response.header.response_code == 2);
    REQUIRE(transport.call_count == 0);
}

TEST_CASE("ForwardingResolver rejects packets that are not DNS responses", "[forwardingresolver]") {
    MockUpstreamTransport transport;

    resolver::ForwardingResolver resolver(
        transport,
        {"8.8.8.8", 53}
    );

    auto request = make_request();

    bool completed = false;
    DNSMessage received_response;

    resolver.async_resolve(
        request,
        [&](DNSMessage _response) {
            completed = true;
            received_response = std::move(_response);
        }
    );

    auto upstream_response = make_response(request);
    upstream_response.header.is_response = false;

    transport.respond(make_success(upstream_response));

    REQUIRE(completed);
    REQUIRE(received_response.header.is_response);
    REQUIRE(received_response.header.response_code == 2);
}

TEST_CASE("ForwardingResolver rejects responses with a different opcode", "[forwardingresolver]") {
    MockUpstreamTransport transport;

    resolver::ForwardingResolver resolver(
        transport,
        {"8.8.8.8", 53}
    );

    auto request = make_request();

    bool completed = false;
    DNSMessage received_response;

    resolver.async_resolve(
        request,
        [&](DNSMessage _response) {
            completed = true;
            received_response = std::move(_response);
        }
    );

    auto upstream_response = make_response(request);
    upstream_response.header.opcode = 1;

    transport.respond(make_success(upstream_response));

    REQUIRE(completed);
    REQUIRE(received_response.header.response_code == 2);
}

TEST_CASE("ForwardingResolver completes a request only once", "[forwardingresolver]") {
    MockUpstreamTransport transport;

    resolver::ForwardingResolver resolver(
        transport,
        {"8.8.8.8", 53}
    );

    auto request = make_request();

    std::size_t completion_count = 0;

    resolver.async_resolve(
        request,
        [&](DNSMessage) {
            ++completion_count;
        }
    );

    auto upstream_response = make_response(request);

    transport.respond_twice(make_success(upstream_response));

    REQUIRE(completion_count == 1);
}

TEST_CASE("ForwardingResolver rejects invalid upstream endpoints", "[forwardingresolver]") {
    MockUpstreamTransport transport;

    SECTION("Empty address") {
        REQUIRE_THROWS_AS(
            resolver::ForwardingResolver(
                transport,
                {"", 53}
            ),
            std::invalid_argument
        );
    }

    SECTION("Zero port") {
        REQUIRE_THROWS_AS(
            resolver::ForwardingResolver(
                transport,
                {"8.8.8.8", 0}
            ),
            std::invalid_argument
        );
    }
}