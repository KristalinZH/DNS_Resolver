#include "dns_codec/DNSNameCodec.hpp"
#include "dns_codec/DNSMessageCodec.hpp"
#include "resolver/recursive/RootHints.hpp"
#include "resolver/recursive/RecursiveResolver.hpp"
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <fstream>
#include <cstdint>
#include <utility>
#include <chrono>
#include <string>
#include <vector>
#include <deque>

namespace {

class TemporaryFile {
public:
    explicit TemporaryFile(const std::string& _content) {
        const auto timestamp =
            std::chrono::steady_clock::now()
                .time_since_epoch()
                .count();

        path = std::filesystem::temp_directory_path() /
            ("recursive_resolver_test_" +
             std::to_string(timestamp) +
             ".root");

        std::ofstream file(path);

        if (!file) {
            throw std::runtime_error(
                "Failed to create temporary test file"
            );
        }

        file << _content;
    }

    ~TemporaryFile() {
        std::error_code error;
        std::filesystem::remove(path, error);
    }

    const std::filesystem::path& get_path() const noexcept {
        return path;
    }

private:
    std::filesystem::path path;
};

class MockUpstreamTransport final : public resolver::UpstreamTransport {
public:
    struct PendingQuery {
        resolver::DNSUpstreamEndpoint destination;
        std::vector<std::uint8_t> query;
        CompletionHandler completion;
    };

    std::deque<PendingQuery> pending_queries;

    std::size_t call_count{0};

    resolver::UpstreamRequestId async_query(
        const resolver::DNSUpstreamEndpoint& _destination,
        std::vector<std::uint8_t> _query,
        CompletionHandler _handler
    ) override {
        pending_queries.push_back({
            _destination,
            std::move(_query),
            std::move(_handler)
        });

        ++call_count;

        return static_cast<resolver::UpstreamRequestId>(
            call_count
        );
    }

    const PendingQuery& next_query() const {
        REQUIRE_FALSE(pending_queries.empty());

        return pending_queries.front();
    }

    DNSMessage decode_next_query() const {
        return dns_codec::decode_message(
            next_query().query
        );
    }

    void respond_next(resolver::UpstreamResult _result) {
        REQUIRE_FALSE(pending_queries.empty());

        auto pending = std::move(pending_queries.front());
        pending_queries.pop_front();

        auto handler = std::move(pending.completion);

        REQUIRE(static_cast<bool>(handler));

        handler(std::move(_result));
    }
};

DNSMessage make_request() {
    DNSMessage request;

    request.header.id = 0x1234;
    request.header.recursion_desired = true;

    request.questions.emplace_back(
        DNSName("www.example.com"),
        DNSType::A,
        DNSClass::IN
    );

    return request;
}

DNSMessage make_upstream_response(const DNSMessage& _query) {
    DNSMessage response;

    response.header.id = _query.header.id;
    response.header.is_response = true;
    response.header.opcode = _query.header.opcode;
    response.header.recursion_desired = false;

    response.questions = _query.questions;

    return response;
}

DNSResourceRecord make_ns_record(const DNSName& _owner, const DNSName& _nameserver) {
    return {
        _owner,
        DNSType::NS,
        DNSClass::IN,
        3600,
        dns_codec::encode_name(_nameserver)
    };
}

DNSResourceRecord make_a_record(const DNSName& _owner, std::uint8_t _first, std::uint8_t _second, std::uint8_t _third, std::uint8_t _fourth) {
    return {
        _owner,
        DNSType::A,
        DNSClass::IN,
        3600,
        {
            _first,
            _second,
            _third,
            _fourth
        }
    };
}

resolver::UpstreamResult make_success(const DNSMessage& _response) {
    return {
        resolver::UpstreamStatus::success,
        dns_codec::encode_message(_response)
    };
}

DNSMessage make_com_referral(const DNSMessage& _query) {
    auto response = make_upstream_response(_query);

    response.authorities.push_back(
        make_ns_record(
            DNSName("com"),
            DNSName("a.gtld-servers.net")
        )
    );

    response.additionals.push_back(
        make_a_record(
            DNSName("a.gtld-servers.net"),
            192, 5, 6, 30
        )
    );

    return response;
}

DNSMessage make_example_com_referral(const DNSMessage& _query) {
    auto response = make_upstream_response(_query);

    response.authorities.push_back(
        make_ns_record(
            DNSName("example.com"),
            DNSName("ns1.example.com")
        )
    );

    response.additionals.push_back(
        make_a_record(
            DNSName("ns1.example.com"),
            192, 0, 2, 53
        )
    );

    return response;
}

DNSMessage make_final_response(const DNSMessage& _query) {
    auto response = make_upstream_response(_query);

    response.header.authoritative_answer = true;

    response.answers.push_back(
        make_a_record(
            DNSName("www.example.com"),
            203, 0, 113, 10
        )
    );

    return response;
}

}
TEST_CASE("RecursiveResolver follows referrals from root to authoritative server", "[recursiveresolver]") {
    TemporaryFile root_hints_file(
        "a.root-servers.net. 3600000 IN A 192.0.2.1\n"
    );

    resolver::RootHints root_hints(
        root_hints_file.get_path()
    );

    MockUpstreamTransport transport;

    resolver::RecursiveResolver resolver(
        transport,
        root_hints
    );

    const auto request = make_request();

    bool completed = false;
    DNSMessage received_response;

    resolver.async_resolve(
        request,
        [&](DNSMessage _response) {
            completed = true;
            received_response = std::move(_response);
        }
    );

    // First query must go to a root server.
    REQUIRE(transport.call_count == 1);
    REQUIRE(transport.next_query().destination.address == "192.0.2.1");
    REQUIRE(transport.next_query().destination.port == 53);

    auto root_query = transport.decode_next_query();

    REQUIRE_FALSE(root_query.header.is_response);
    REQUIRE_FALSE(root_query.header.recursion_desired);
    REQUIRE(root_query.questions.size() == 1);
    REQUIRE(root_query.questions[0].name == DNSName("www.example.com"));

    // Root server refers us to the .com TLD server.
    transport.respond_next(
        make_success(make_com_referral(root_query))
    );

    REQUIRE(transport.call_count == 2);

    auto tld_query = transport.decode_next_query();

    REQUIRE_FALSE(tld_query.header.recursion_desired);
    REQUIRE(tld_query.questions[0].name == DNSName("www.example.com"));

    REQUIRE(
        transport.next_query().destination.address == "192.5.6.30"
    );
    REQUIRE(transport.next_query().destination.port == 53);

    // TLD server refers us to the authoritative server.
    transport.respond_next(
        make_success(make_example_com_referral(tld_query))
    );

    REQUIRE(transport.call_count == 3);

    auto authoritative_query = transport.decode_next_query();

    REQUIRE_FALSE(authoritative_query.header.recursion_desired);
    REQUIRE(
        authoritative_query.questions[0].name ==
        DNSName("www.example.com")
    );

    REQUIRE(
        transport.next_query().destination.address == "192.0.2.53"
    );
    REQUIRE(transport.next_query().destination.port == 53);

    // The authoritative server returns the final A record.
    transport.respond_next(
        make_success(make_final_response(authoritative_query))
    );

    REQUIRE(completed);
    REQUIRE(received_response.header.is_response);
    REQUIRE(received_response.header.authoritative_answer);
    REQUIRE(received_response.header.id == request.header.id);

    REQUIRE(received_response.answers.size() == 1);
    REQUIRE(
        received_response.answers[0].name ==
        DNSName("www.example.com")
    );
    REQUIRE(received_response.answers[0].type == DNSType::A);

    REQUIRE(
        received_response.answers[0].rdata ==
        std::vector<std::uint8_t>{203, 0, 113, 10}
    );

    REQUIRE(transport.pending_queries.empty());
}

TEST_CASE("RecursiveResolver tries another root server after network failure", "[recursiveresolver]") {
    TemporaryFile root_hints_file(
        "a.root-servers.net. 3600000 IN A 192.0.2.1\n"
        "b.root-servers.net. 3600000 IN A 192.0.2.2\n"
    );

    resolver::RootHints root_hints(root_hints_file.get_path());
    MockUpstreamTransport transport;

    resolver::RecursiveResolver resolver(transport, root_hints);

    const auto request = make_request();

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
    REQUIRE(
        transport.next_query().destination.address == "192.0.2.1"
    );

    // First root server fails.
    transport.respond_next({
        resolver::UpstreamStatus::network_error,
        {}
    });

    REQUIRE(transport.call_count == 2);
    REQUIRE(
        transport.next_query().destination.address == "192.0.2.2"
    );

    const auto query = transport.decode_next_query();

    // Second root server returns an answer.
    transport.respond_next(
        make_success(make_final_response(query))
    );

    REQUIRE(completed);
    REQUIRE(received_response.header.is_response);
    REQUIRE(received_response.header.id == request.header.id);
    REQUIRE(received_response.answers.size() == 1);
    REQUIRE(transport.pending_queries.empty());
}

TEST_CASE("RecursiveResolver returns NXDOMAIN from upstream", "[recursiveresolver]") {
    TemporaryFile root_hints_file(
        "a.root-servers.net. 3600000 IN A 192.0.2.1\n"
    );

    resolver::RootHints root_hints(root_hints_file.get_path());
    MockUpstreamTransport transport;

    resolver::RecursiveResolver resolver(transport, root_hints);

    const auto request = make_request();

    bool completed = false;
    DNSMessage received_response;

    resolver.async_resolve(
        request,
        [&](DNSMessage _response) {
            completed = true;
            received_response = std::move(_response);
        }
    );

    const auto query = transport.decode_next_query();

    DNSMessage upstream_response = make_upstream_response(query);
    upstream_response.header.response_code = 3;

    transport.respond_next(
        make_success(upstream_response)
    );

    REQUIRE(completed);
    REQUIRE(received_response.header.is_response);
    REQUIRE(received_response.header.response_code == 3);
    REQUIRE(received_response.header.id == request.header.id);
    REQUIRE(received_response.answers.empty());
    REQUIRE(transport.pending_queries.empty());
}

// TEST_CASE("RecursiveResolver returns SERVFAIL when referral has no usable glue", "[recursiveresolver]") {
//     TemporaryFile root_hints_file(
//         "a.root-servers.net. 3600000 IN A 192.0.2.1\n"
//     );

//     resolver::RootHints root_hints(root_hints_file.get_path());
//     MockUpstreamTransport transport;

//     resolver::RecursiveResolver resolver(transport, root_hints);

//     const auto request = make_request();

//     bool completed = false;
//     DNSMessage received_response;

//     resolver.async_resolve(
//         request,
//         [&](DNSMessage _response) {
//             completed = true;
//             received_response = std::move(_response);
//         }
//     );

//     const auto query = transport.decode_next_query();

//     DNSMessage referral = make_upstream_response(query);

//     referral.authorities.push_back(
//         make_ns_record(
//             DNSName("com"),
//             DNSName("a.gtld-servers.net")
//         )
//     );

//     // No corresponding A glue record is provided.
//     transport.respond_next(make_success(referral));

//     REQUIRE(completed);
//     REQUIRE(received_response.header.is_response);
//     REQUIRE(received_response.header.response_code == 2);
//     REQUIRE(received_response.header.id == request.header.id);
//     REQUIRE(received_response.answers.empty());
//     REQUIRE(transport.pending_queries.empty());
//     REQUIRE(transport.call_count == 1);
// }

TEST_CASE("RecursiveResolver resolves nameserver address when referral has no glue", "[recursiveresolver]") {
    TemporaryFile root_hints_file(
        "a.root-servers.net. 3600000 IN A 192.0.2.1\n"
    );

    resolver::RootHints root_hints(root_hints_file.get_path());
    MockUpstreamTransport transport;

    resolver::RecursiveResolver resolver(transport, root_hints);

    const auto request = make_request();

    bool completed = false;
    DNSMessage received_response;

    resolver.async_resolve(
        request,
        [&](DNSMessage _response) {
            completed = true;
            received_response = std::move(_response);
        }
    );

    // 1. Root server refers the original query to the .com servers.
    //    No glue address is provided for a.gtld-servers.net.
    const auto original_query = transport.decode_next_query();

    DNSMessage com_referral = make_upstream_response(original_query);

    com_referral.authorities.push_back(
        make_ns_record(
            DNSName("com"),
            DNSName("a.gtld-servers.net")
        )
    );

    transport.respond_next(make_success(com_referral));

    REQUIRE_FALSE(completed);
    REQUIRE(transport.call_count == 2);

    // 2. The resolver starts a separate lookup for the missing
    //    nameserver address.
    const auto nameserver_lookup = transport.decode_next_query();

    REQUIRE(nameserver_lookup.questions.size() == 1);
    REQUIRE(
        nameserver_lookup.questions.front().name
        == DNSName("a.gtld-servers.net")
    );
    REQUIRE(
        nameserver_lookup.questions.front().type == DNSType::A
    );

    // 3. The root server refers the nameserver lookup to .net.
    //    This referral contains glue for a.gtld-servers.net.
    DNSMessage net_referral = make_upstream_response(nameserver_lookup);

    net_referral.authorities.push_back(
        make_ns_record(
            DNSName("net"),
            DNSName("a.gtld-servers.net")
        )
    );

    net_referral.additionals.push_back(
        DNSResourceRecord{
            DNSName("a.gtld-servers.net"),
            DNSType::A,
            DNSClass::IN,
            300,
            {192, 0, 2, 2}
        }
    );

    transport.respond_next(make_success(net_referral));

    REQUIRE_FALSE(completed);
    REQUIRE(transport.call_count == 3);

    // 4. The .net server returns the actual address of
    //    a.gtld-servers.net.
    const auto authoritative_nameserver_query =
        transport.decode_next_query();

    REQUIRE(
        authoritative_nameserver_query.questions.front().name
        == DNSName("a.gtld-servers.net")
    );
    REQUIRE(
        authoritative_nameserver_query.questions.front().type
        == DNSType::A
    );

    DNSMessage nameserver_answer =
        make_upstream_response(authoritative_nameserver_query);

    nameserver_answer.answers.push_back(
        DNSResourceRecord{
            DNSName("a.gtld-servers.net"),
            DNSType::A,
            DNSClass::IN,
            300,
            {192, 0, 2, 53}
        }
    );

    transport.respond_next(make_success(nameserver_answer));

    REQUIRE_FALSE(completed);
    REQUIRE(transport.call_count == 4);

    // 5. The resolver continues the original query using the
    //    address it has just discovered.
    const auto final_query = transport.decode_next_query();

    REQUIRE(final_query.questions.size() == 1);
    REQUIRE(
        final_query.questions.front().name
        == request.questions.front().name
    );
    REQUIRE(
        final_query.questions.front().type
        == request.questions.front().type
    );

    // 6. The authoritative server returns the final answer.
    transport.respond_next(
        make_success(make_final_response(final_query))
    );

    REQUIRE(completed);
    REQUIRE(received_response.header.is_response);
    REQUIRE(received_response.header.response_code == 0);
    REQUIRE(received_response.header.id == request.header.id);
    REQUIRE(received_response.answers.size() == 1);
    REQUIRE(transport.pending_queries.empty());
    REQUIRE(transport.call_count == 4);
}

TEST_CASE("RecursiveResolver returns SERVFAIL when iteration limit is reached", "[recursiveresolver]") {
    TemporaryFile root_hints_file(
        "a.root-servers.net. 3600000 IN A 192.0.2.1\n"
    );

    resolver::RootHints root_hints(root_hints_file.get_path());
    MockUpstreamTransport transport;

    resolver::RecursiveResolver resolver(
        transport,
        root_hints,
        2
    );

    const auto request = make_request();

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

    auto root_query = transport.decode_next_query();

    transport.respond_next(
        make_success(make_com_referral(root_query))
    );

    REQUIRE(transport.call_count == 2);

    auto tld_query = transport.decode_next_query();

    transport.respond_next(
        make_success(make_example_com_referral(tld_query))
    );

    REQUIRE(completed);
    REQUIRE(received_response.header.is_response);
    REQUIRE(received_response.header.response_code == 2);
    REQUIRE(received_response.header.id == request.header.id);
    REQUIRE(transport.call_count == 2);
    REQUIRE(transport.pending_queries.empty());
}

TEST_CASE("RecursiveResolver returns SERVFAIL after invalid upstream response", "[recursiveresolver]") {
    TemporaryFile root_hints_file(
        "a.root-servers.net. 3600000 IN A 192.0.2.1\n"
    );

    resolver::RootHints root_hints(root_hints_file.get_path());
    MockUpstreamTransport transport;

    resolver::RecursiveResolver resolver(transport, root_hints);

    const auto request = make_request();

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

    transport.respond_next({
        resolver::UpstreamStatus::success,
        {0x12, 0x34, 0x56}
    });

    REQUIRE(completed);
    REQUIRE(received_response.header.is_response);
    REQUIRE(received_response.header.response_code == 2);
    REQUIRE(received_response.header.id == request.header.id);
    REQUIRE(received_response.answers.empty());
    REQUIRE(transport.pending_queries.empty());
}

TEST_CASE("RecursiveResolver follows a CNAME record and resolves its target", "[recursiveresolver]") {
    TemporaryFile root_hints_file(
        "a.root-servers.net. 3600000 IN A 192.0.2.1\n"
    );

    resolver::RootHints root_hints(root_hints_file.get_path());
    MockUpstreamTransport transport;

    resolver::RecursiveResolver resolver(transport, root_hints);

    const auto request = make_request();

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

    const auto first_query = transport.decode_next_query();

    DNSMessage cname_response = make_upstream_response(first_query);

    const DNSName cname_target("server.example.net");

    cname_response.answers.push_back({
        DNSName("www.example.com"),
        DNSType::CNAME,
        DNSClass::IN,
        3600,
        dns_codec::encode_name(cname_target)
    });

    transport.respond_next(make_success(cname_response));

    REQUIRE(transport.call_count == 2);

    const auto second_query = transport.decode_next_query();

    REQUIRE(second_query.questions.size() == 1);
    REQUIRE(second_query.questions[0].name == cname_target);
    REQUIRE(second_query.questions[0].type == DNSType::A);
    REQUIRE_FALSE(second_query.header.recursion_desired);

    DNSMessage final_response = make_upstream_response(second_query);

    final_response.header.authoritative_answer = true;

    final_response.answers.push_back(
        make_a_record(cname_target, 198, 51, 100, 42)
    );

    transport.respond_next(make_success(final_response));

    REQUIRE(completed);
    REQUIRE(received_response.header.is_response);
    REQUIRE(received_response.header.id == request.header.id);
    REQUIRE(received_response.header.recursion_available);

    REQUIRE(received_response.questions.size() == 1);
    REQUIRE(
        received_response.questions[0].name ==
        DNSName("www.example.com")
    );

    REQUIRE(received_response.answers.size() == 2);

    REQUIRE(received_response.answers[0].type == DNSType::CNAME);
    REQUIRE(
        received_response.answers[0].name ==
        DNSName("www.example.com")
    );

    REQUIRE(
        received_response.answers[0].rdata ==
        dns_codec::encode_name(cname_target)
    );

    REQUIRE(received_response.answers[1].type == DNSType::A);
    REQUIRE(received_response.answers[1].name == cname_target);
    REQUIRE(
        received_response.answers[1].rdata ==
        std::vector<std::uint8_t>{198, 51, 100, 42}
    );

    REQUIRE(transport.pending_queries.empty());
}

TEST_CASE("RecursiveResolver follows a multi-step CNAME chain", "[recursiveresolver]") {
    TemporaryFile root_hints_file(
        "a.root-servers.net. 3600000 IN A 192.0.2.1\n"
    );

    resolver::RootHints root_hints(root_hints_file.get_path());
    MockUpstreamTransport transport;

    resolver::RecursiveResolver resolver(transport, root_hints);

    const auto request = make_request();

    const DNSName first_target("alias.example.net");
    const DNSName second_target("server.example.org");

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

    const auto first_query = transport.decode_next_query();

    DNSMessage first_cname_response = make_upstream_response(first_query);

    first_cname_response.answers.push_back({
        DNSName("www.example.com"),
        DNSType::CNAME,
        DNSClass::IN,
        3600,
        dns_codec::encode_name(first_target)
    });

    transport.respond_next(make_success(first_cname_response));

    REQUIRE(transport.call_count == 2);

    const auto second_query = transport.decode_next_query();

    REQUIRE(second_query.questions[0].name == first_target);

    DNSMessage second_cname_response = make_upstream_response(second_query);

    second_cname_response.answers.push_back({
        first_target,
        DNSType::CNAME,
        DNSClass::IN,
        3600,
        dns_codec::encode_name(second_target)
    });

    transport.respond_next(make_success(second_cname_response));

    REQUIRE(transport.call_count == 3);

    const auto third_query = transport.decode_next_query();

    REQUIRE(third_query.questions[0].name == second_target);

    DNSMessage final_response = make_upstream_response(third_query);

    final_response.header.authoritative_answer = true;

    final_response.answers.push_back(
        make_a_record(second_target, 203, 0, 113, 25)
    );

    transport.respond_next(make_success(final_response));

    REQUIRE(completed);
    REQUIRE(received_response.header.is_response);
    REQUIRE(received_response.header.id == request.header.id);

    REQUIRE(received_response.questions.size() == 1);
    REQUIRE(
        received_response.questions[0].name ==
        DNSName("www.example.com")
    );

    REQUIRE(received_response.answers.size() == 3);

    REQUIRE(received_response.answers[0].type == DNSType::CNAME);
    REQUIRE(received_response.answers[0].name == DNSName("www.example.com"));

    REQUIRE(received_response.answers[1].type == DNSType::CNAME);
    REQUIRE(received_response.answers[1].name == first_target);

    REQUIRE(received_response.answers[2].type == DNSType::A);
    REQUIRE(received_response.answers[2].name == second_target);

    REQUIRE(
        received_response.answers[2].rdata ==
        std::vector<std::uint8_t>{203, 0, 113, 25}
    );

    REQUIRE(transport.call_count == 3);
    REQUIRE(transport.pending_queries.empty());
}

TEST_CASE("RecursiveResolver detects a CNAME loop", "[recursiveresolver]") {
    TemporaryFile root_hints_file(
        "a.root-servers.net. 3600000 IN A 192.0.2.1\n"
    );

    resolver::RootHints root_hints(root_hints_file.get_path());
    MockUpstreamTransport transport;

    resolver::RecursiveResolver resolver(transport, root_hints);

    const auto request = make_request();

    const DNSName alias_name("alias.example.net");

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

    const auto first_query = transport.decode_next_query();

    DNSMessage first_response = make_upstream_response(first_query);

    first_response.answers.push_back({
        DNSName("www.example.com"),
        DNSType::CNAME,
        DNSClass::IN,
        3600,
        dns_codec::encode_name(alias_name)
    });

    transport.respond_next(make_success(first_response));

    REQUIRE(transport.call_count == 2);

    const auto second_query = transport.decode_next_query();

    REQUIRE(second_query.questions[0].name == alias_name);

    DNSMessage second_response = make_upstream_response(second_query);

    second_response.answers.push_back({
        alias_name,
        DNSType::CNAME,
        DNSClass::IN,
        3600,
        dns_codec::encode_name(DNSName("www.example.com"))
    });

    transport.respond_next(make_success(second_response));

    REQUIRE(completed);
    REQUIRE(received_response.header.is_response);
    REQUIRE(received_response.header.response_code == 2);
    REQUIRE(received_response.header.id == request.header.id);

    REQUIRE(received_response.questions.size() == 1);
    REQUIRE(
        received_response.questions[0].name ==
        DNSName("www.example.com")
    );

    REQUIRE(received_response.answers.empty());
    REQUIRE(transport.call_count == 2);
    REQUIRE(transport.pending_queries.empty());
}

TEST_CASE("RecursiveResolver directly returns a CNAME record when requested", "[recursiveresolver]") {
    TemporaryFile root_hints_file(
        "a.root-servers.net. 3600000 IN A 192.0.2.1\n"
    );

    resolver::RootHints root_hints(root_hints_file.get_path());
    MockUpstreamTransport transport;

    resolver::RecursiveResolver resolver(transport, root_hints);

    DNSMessage request = make_request();
    request.questions[0].type = DNSType::CNAME;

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

    const auto query = transport.decode_next_query();

    REQUIRE(query.questions[0].type == DNSType::CNAME);

    const DNSName cname_target("server.example.net");

    DNSMessage upstream_response = make_upstream_response(query);

    upstream_response.answers.push_back({
        DNSName("www.example.com"),
        DNSType::CNAME,
        DNSClass::IN,
        3600,
        dns_codec::encode_name(cname_target)
    });

    transport.respond_next(make_success(upstream_response));

    REQUIRE(completed);
    REQUIRE(received_response.header.is_response);
    REQUIRE(received_response.header.id == request.header.id);

    REQUIRE(received_response.questions.size() == 1);
    REQUIRE(received_response.questions[0].type == DNSType::CNAME);

    REQUIRE(received_response.answers.size() == 1);
    REQUIRE(received_response.answers[0].type == DNSType::CNAME);
    REQUIRE(
        received_response.answers[0].rdata ==
        dns_codec::encode_name(cname_target)
    );

    REQUIRE(transport.call_count == 1);
    REQUIRE(transport.pending_queries.empty());
}


TEST_CASE("RecursiveResolver returns FORMERR when request has no questions", "[recursiveresolver]") {
    TemporaryFile root_hints_file(
        "a.root-servers.net. 3600000 IN A 192.0.2.1\n"
    );

    resolver::RootHints root_hints(root_hints_file.get_path());
    MockUpstreamTransport transport;

    resolver::RecursiveResolver resolver(transport, root_hints);

    auto request = make_request();
    request.questions.clear();

    bool completed = false;
    DNSMessage received_response;

    resolver.async_resolve(
        request,
        [&](DNSMessage _response) {
            completed = true;
            received_response = std::move(_response);
        }
    );

    REQUIRE(completed);
    REQUIRE(received_response.header.is_response);
    REQUIRE(received_response.header.id == request.header.id);
    REQUIRE(received_response.header.response_code == 1);
    REQUIRE(received_response.header.recursion_available);
    REQUIRE(received_response.questions.empty());

    REQUIRE(transport.call_count == 0);
    REQUIRE(transport.pending_queries.empty());
}

TEST_CASE("RecursiveResolver returns FORMERR when request has multiple questions", "[recursiveresolver]") {
    TemporaryFile root_hints_file(
        "a.root-servers.net. 3600000 IN A 192.0.2.1\n"
    );

    resolver::RootHints root_hints(root_hints_file.get_path());
    MockUpstreamTransport transport;

    resolver::RecursiveResolver resolver(transport, root_hints);

    auto request = make_request();

    request.questions.emplace_back(
        DNSName("example.org"),
        DNSType::AAAA,
        DNSClass::IN
    );

    request.questions.emplace_back(
        DNSName("example.net"),
        DNSType::MX,
        DNSClass::IN
    );

    bool completed = false;
    DNSMessage received_response;

    resolver.async_resolve(
        request,
        [&](DNSMessage _response) {
            completed = true;
            received_response = std::move(_response);
        }
    );

    REQUIRE(completed);
    REQUIRE(received_response.header.is_response);
    REQUIRE(received_response.header.id == request.header.id);
    REQUIRE(received_response.header.response_code == 1);
    REQUIRE(received_response.header.recursion_available);

    REQUIRE(received_response.questions.size() == 3);
    REQUIRE(received_response.questions[0].name == DNSName("www.example.com"));
    REQUIRE(received_response.questions[1].name == DNSName("example.org"));
    REQUIRE(received_response.questions[2].name == DNSName("example.net"));

    REQUIRE(transport.call_count == 0);
    REQUIRE(transport.pending_queries.empty());
}
