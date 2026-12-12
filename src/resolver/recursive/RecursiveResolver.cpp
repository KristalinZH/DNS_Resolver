#include "resolver/recursive/RecursiveResolver.hpp"
#include "dns_codec/DNSMessageCodec.hpp"
#include "dns_codec/DNSNameCodec.hpp"
#include <arpa/inet.h>
#include <functional>
#include <stdexcept>
#include <algorithm>
#include <optional>
#include <cstdint>
#include <utility>
#include <memory>
#include <string>
#include <vector>

namespace resolver {

namespace {

using EndpointList = std::vector<DNSUpstreamEndpoint>;

constexpr std::size_t MAX_NS_RESOLUTION_DEPTH = 8;

bool same_endpoint(const DNSUpstreamEndpoint& _left, const DNSUpstreamEndpoint& _right) {
    return _left.address == _right.address && _left.port == _right.port;
}

void add_unique_endpoint(EndpointList& _endpoints, DNSUpstreamEndpoint _endpoint) {
    const auto existing = std::find_if(
        _endpoints.begin(),
        _endpoints.end(),
        [&_endpoint](const DNSUpstreamEndpoint& _current) {
            return same_endpoint(_current, _endpoint);
        }
    );

    if (existing == _endpoints.end()) {
        _endpoints.push_back(std::move(_endpoint));
    }
}

DNSMessage make_servfail_response(const DNSMessage& _request) {
    DNSMessage response;

    response.header.id = _request.header.id;
    response.header.is_response = true;
    response.header.opcode = _request.header.opcode;
    response.header.recursion_desired = _request.header.recursion_desired;
    response.header.recursion_available = true;
    response.header.response_code = 2;

    response.questions = _request.questions;

    return response;
}

std::optional<DNSName> decode_cname_target(const DNSResourceRecord& _record) {
    if (_record.type != DNSType::CNAME || _record.record_class != DNSClass::IN) {
        return std::nullopt;
    }

    try {
        const auto decoded = dns_codec::decode_name(_record.rdata, 0);

        if (decoded.next_offset != _record.rdata.size()) {
            return std::nullopt;
        }

        return decoded.name;
    } catch (const std::exception&) {
        return std::nullopt;
    }
}

bool is_matching_response(const DNSMessage& _response, const DNSMessage& _request) {
    if (!_response.header.is_response) {
        return false;
    }

    if (_response.header.opcode != _request.header.opcode) {
        return false;
    }

    if (_response.questions.size() != _request.questions.size()) {
        return false;
    }

    for (std::size_t i = 0; i < _request.questions.size(); ++i) {
        const DNSQuestion& expected = _request.questions[i];
        const DNSQuestion& actual = _response.questions[i];

        if (actual.name != expected.name || actual.type != expected.type || actual.record_class != expected.record_class) {
            return false;
        }
    }

    return true;
}

struct ReferralInfo {
    DNSName zone;
    std::vector<DNSName> name_servers;
    EndpointList glue_endpoints;
    std::vector<DNSName> name_servers_without_glue;
};

std::optional<ReferralInfo> find_referral_info(const DNSMessage& _response, const DNSName& _question_name, const DNSName& _current_zone) {
    const DNSResourceRecord* best_referral = nullptr;
    std::size_t best_zone_depth = _current_zone.label_count();

    // Find the most specific NS referral that contains the question name.
    for (const DNSResourceRecord& record : _response.authorities) {
        if (record.type != DNSType::NS || record.record_class != DNSClass::IN) {
            continue;
        }

        if (!_question_name.is_subdomain_of(record.name)) {
            continue;
        }

        const std::size_t zone_depth = record.name.label_count();

        // A referral must move us further down the DNS hierarchy.
        if (zone_depth <= best_zone_depth) {
            continue;
        }

        best_zone_depth = zone_depth;
        best_referral = &record;
    }

    if (best_referral == nullptr) {
        return std::nullopt;
    }

    ReferralInfo info{best_referral->name, {}, {}, {}};

    // Collect all NS targets for the selected zone.
    for (const DNSResourceRecord& record : _response.authorities) {
        if (record.type != DNSType::NS || record.record_class != DNSClass::IN || record.name != info.zone) {
            continue;
        }

        try {
            const auto decoded = dns_codec::decode_name(record.rdata, 0);

            if (decoded.next_offset != record.rdata.size()) {
                continue;
            }

            const auto existing = std::find(
                info.name_servers.begin(),
                info.name_servers.end(),
                decoded.name
            );

            if (existing == info.name_servers.end()) {
                info.name_servers.push_back(decoded.name);
            }
        } catch (const std::exception&) {
            // Ignore malformed NS records.
        }
    }

    // Collect IPv4 and IPv6 glue records matching the NS names.
    for (const DNSName& name_server : info.name_servers) {
        bool has_glue = false;

        for (const DNSResourceRecord& record : _response.additionals) {
            if (record.name != name_server || record.record_class != DNSClass::IN) {
                continue;
            }

            if (record.type == DNSType::A && record.rdata.size() == 4) {
                char address_buffer[INET_ADDRSTRLEN]{};

                if (inet_ntop(AF_INET, record.rdata.data(), address_buffer, sizeof(address_buffer)) == nullptr) {
                    continue;
                }

                add_unique_endpoint(
                    info.glue_endpoints,
                    DNSUpstreamEndpoint{address_buffer, 53}
                );

                has_glue = true;
            } else if (record.type == DNSType::AAAA && record.rdata.size() == 16) {
                char address_buffer[INET6_ADDRSTRLEN]{};

                if (inet_ntop(
                        AF_INET6,
                        record.rdata.data(),
                        address_buffer,
                        sizeof(address_buffer)
                    ) == nullptr) {
                    continue;
                }

                add_unique_endpoint(
                    info.glue_endpoints,
                    DNSUpstreamEndpoint{address_buffer, 53}
                );

                has_glue = true;
            }
        }

        if (!has_glue) {
            info.name_servers_without_glue.push_back(name_server);
        }
    }
    return info;
}

EndpointList extract_address_records(const DNSMessage& _response, DNSType _type) {
    EndpointList endpoints;

    for (const DNSResourceRecord& record : _response.answers) {
        if (record.type != _type || record.record_class != DNSClass::IN) {
            continue;
        }

        if (_type == DNSType::A && record.rdata.size() == 4) {
            char address_buffer[INET_ADDRSTRLEN]{};

            if (inet_ntop(AF_INET, record.rdata.data(), address_buffer, sizeof(address_buffer)) == nullptr) {
                continue;
            }

            add_unique_endpoint(
                endpoints,
                DNSUpstreamEndpoint{address_buffer, 53}
            );
        } else if (_type == DNSType::AAAA && record.rdata.size() == 16) {
            char address_buffer[INET6_ADDRSTRLEN]{};

            if (inet_ntop(
                    AF_INET6,
                    record.rdata.data(),
                    address_buffer,
                    sizeof(address_buffer)
                ) == nullptr) {
                continue;
            }

            add_unique_endpoint(
                endpoints,
                DNSUpstreamEndpoint{address_buffer, 53}
            );
        }
    }

    return endpoints;
}

class ResolutionState final
    : public std::enable_shared_from_this<ResolutionState> {
public:
    using SharedIterationCounter = std::shared_ptr<std::size_t>;

    ResolutionState(
        UpstreamTransport& _transport,
        const RootHints& _root_hints,
        std::size_t _max_iterations,
        SharedIterationCounter _shared_iterations,
        std::size_t _resolution_depth,
        DNSMessage _request,
        Resolver::CompletionHandler _handler
    )
        : transport(_transport),
          root_hints(_root_hints),
          max_iterations(_max_iterations),
          shared_iterations(std::move(_shared_iterations)),
          resolution_depth(_resolution_depth),
          request(std::move(_request)),
          handler(std::move(_handler)),
          current_zone("."),
          current_name(request.questions.front().name)
    {
        visited_names.push_back(current_name);
    }

    void start() {
        EndpointList root_endpoints;

        for (const RootServer& server : root_hints.servers()) {
            add_unique_endpoint(root_endpoints, server.endpoint);
        }

        try_endpoints(std::move(root_endpoints), DNSName("."));
    }

private:
    void try_endpoints(EndpointList _endpoints, DNSName _zone) {
        if (completed) {
            return;
        }

        if (*shared_iterations >= max_iterations || _endpoints.empty()) {
            finish_servfail();
            return;
        }

        current_endpoints = std::move(_endpoints);
        current_endpoint_index = 0;
        current_zone = std::move(_zone);

        try_next_endpoint();
    }

    void try_next_endpoint() {
        if (completed) {
            return;
        }

        if (*shared_iterations >= max_iterations || current_endpoint_index >= current_endpoints.size()) {
            finish_servfail();
            return;
        }

        const DNSUpstreamEndpoint endpoint =
            current_endpoints[current_endpoint_index++];

        DNSMessage query = request;
        query.questions.front().name = current_name;
        query.header.is_response = false;
        query.header.authoritative_answer = false;
        query.header.truncated = false;
        query.header.recursion_desired = false;
        query.header.recursion_available = false;
        query.header.authenticated_data = false;
        query.header.response_code = 0;

        std::vector<std::uint8_t> packet;

        try {
            packet = dns_codec::encode_message(query);
        } catch (const std::exception&) {
            finish_servfail();
            return;
        }

        ++(*shared_iterations);

        auto self = shared_from_this();

        try {
            transport.async_query(
                endpoint,
                std::move(packet),
                [self](UpstreamResult _result) {
                    self->handle_result(std::move(_result));
                }
            );
        } catch (const std::exception&) {
            try_next_endpoint();
        }
    }

    void handle_result(UpstreamResult _result) {
        if (completed) {
            return;
        }

        if (_result.status != UpstreamStatus::success) {
            try_next_endpoint();
            return;
        }

        DNSMessage response;

        try {
            response = dns_codec::decode_message(_result.response);
        } catch (const std::exception&) {
            try_next_endpoint();
            return;
        }

        DNSMessage expected_query = request;
        expected_query.questions.front().name = current_name;

        if (!is_matching_response(response, expected_query)) {
            try_next_endpoint();
            return;
        }

        // DNS errors such as NXDOMAIN are final responses.
        if (response.header.response_code != 0) {
            finish_with_response(std::move(response));
            return;
        }

        const DNSQuestion& original_question = request.questions.front();

        // If the requested record type is CNAME, return it directly.
        if (original_question.type == DNSType::CNAME
            && !response.answers.empty()) {
            finish_with_response(std::move(response));
            return;
        }

        // Check whether the response contains the requested record.
        const bool has_requested_answer = std::any_of(
            response.answers.begin(),
            response.answers.end(),
            [this, &original_question](const DNSResourceRecord& _record) {
                return _record.name == current_name
                    && _record.type == original_question.type
                    && _record.record_class == original_question.record_class;
            }
        );

        if (has_requested_answer) {
            finish_with_response(std::move(response));
            return;
        }

        // Look for a CNAME pointing to another domain name.
        const auto cname_record = std::find_if(
            response.answers.begin(),
            response.answers.end(),
            [this](const DNSResourceRecord& _record) {
                return _record.name == current_name
                    && _record.type == DNSType::CNAME
                    && _record.record_class == DNSClass::IN;
            }
        );

        if (cname_record != response.answers.end()) {
            const auto target = decode_cname_target(*cname_record);

            if (!target.has_value()) {
                finish_servfail();
                return;
            }

            // Prevent CNAME loops.
            const auto already_visited = std::find(
                visited_names.begin(),
                visited_names.end(),
                *target
            );

            if (already_visited != visited_names.end()) {
                finish_servfail();
                return;
            }

            visited_names.push_back(*target);

            accumulated_answers.insert(
                accumulated_answers.end(),
                response.answers.begin(),
                response.answers.end()
            );

            current_name = *target;

            // The CNAME target may belong to a completely different zone.
            // Restart iterative resolution from the root servers.
            EndpointList root_endpoints;

            for (const RootServer& server : root_hints.servers()) {
                add_unique_endpoint(root_endpoints, server.endpoint);
            }

            try_endpoints(std::move(root_endpoints), DNSName("."));
            return;
        }

        const auto referral = find_referral_info(
            response,
            current_name,
            current_zone
        );

        if (!referral.has_value()) {
            finish_servfail();
            return;
        }

        if (referral->zone.label_count() <= current_zone.label_count()) {
            finish_servfail();
            return;
        }

        if (referral->name_servers.empty()) {
            finish_servfail();
            return;
        }

        resolve_referral_endpoints(*referral);
    }

    void resolve_referral_endpoints(const ReferralInfo& _referral) {
        if (completed) {
            return;
        }

        pending_referral_zone = _referral.zone;
        resolved_referral_endpoints = _referral.glue_endpoints;

        // Only NS names without glue require additional resolution.
        pending_name_servers = _referral.name_servers_without_glue;
        pending_name_server_index = 0;

        // All name servers already have usable glue addresses.
        if (pending_name_servers.empty()) {
            if (resolved_referral_endpoints.empty()) {
                finish_servfail();
                return;
            }

            try_endpoints(
                std::move(resolved_referral_endpoints),
                pending_referral_zone
            );
            return;
        }

        if (resolution_depth >= MAX_NS_RESOLUTION_DEPTH) {
            finish_servfail();
            return;
        }

        // Resolve missing NS addresses while preserving the glue
        // addresses that were already collected.
        resolve_next_nameserver();
    }
    void resolve_next_nameserver() {
        if (completed) {
            return;
        }

        if (pending_name_server_index >= pending_name_servers.size()) {
            if (resolved_referral_endpoints.empty()) {
                finish_servfail();
                return;
            }

            try_endpoints(
                std::move(resolved_referral_endpoints),
                pending_referral_zone
            );
            return;
        }

        const DNSName name_server =
            pending_name_servers[pending_name_server_index++];

        auto self = shared_from_this();

        lookup_nameserver_address(
            name_server,
            DNSType::A,
            [self, name_server](EndpointList _endpoints) {
                if (self->completed) {
                    return;
                }

                if (!_endpoints.empty()) {
                    for (auto& endpoint : _endpoints) {
                        add_unique_endpoint(
                            self->resolved_referral_endpoints,
                            std::move(endpoint)
                        );
                    }

                    self->resolve_next_nameserver();
                    return;
                }

                self->lookup_nameserver_address(
                    name_server,
                    DNSType::AAAA,
                    [self](EndpointList _ipv6_endpoints) {
                        if (self->completed) {
                            return;
                        }

                        for (auto& endpoint : _ipv6_endpoints) {
                            add_unique_endpoint(
                                self->resolved_referral_endpoints,
                                std::move(endpoint)
                            );
                        }

                        self->resolve_next_nameserver();
                    }
                );
            }
        );
    }

    void lookup_nameserver_address(const DNSName& _name_server, DNSType _type, std::function<void(EndpointList)> _handler) {
        if (completed) {
            return;
        }

        if (*shared_iterations >= max_iterations
            || resolution_depth >= MAX_NS_RESOLUTION_DEPTH) {
            _handler({});
            return;
        }

        DNSMessage lookup_request;
        lookup_request.header.recursion_desired = false;

        lookup_request.questions.emplace_back(
            _name_server,
            _type,
            DNSClass::IN
        );

        auto child_state = std::make_shared<ResolutionState>(
            transport,
            root_hints,
            max_iterations,
            shared_iterations,
            resolution_depth + 1,
            std::move(lookup_request),
            [_handler = std::move(_handler), _type](DNSMessage _response) mutable {
                if (_response.header.response_code != 0) {
                    _handler({});
                    return;
                }

                _handler(extract_address_records(_response, _type));
            }
        );

        child_state->start();
    }

    DNSName find_referral_zone(const DNSMessage& _response) const {
        const DNSName& question_name = current_name;

        const DNSResourceRecord* best_referral = nullptr;
        std::size_t best_zone_depth = current_zone.label_count();

        for (const DNSResourceRecord& record : _response.authorities) {
            if (record.type != DNSType::NS
                || record.record_class != DNSClass::IN
                || !question_name.is_subdomain_of(record.name)) {
                continue;
            }

            const std::size_t zone_depth = record.name.label_count();

            if (zone_depth > best_zone_depth) {
                best_zone_depth = zone_depth;
                best_referral = &record;
            }
        }

        if (best_referral == nullptr) {
            return current_zone;
        }

        return best_referral->name;
    }

    void finish_with_response(DNSMessage _response) {
        if (completed) {
            return;
        }

        completed = true;

        // The client must receive its original question, not the CNAME target.
        _response.questions = request.questions;

        if (!accumulated_answers.empty()) {
            accumulated_answers.insert(
                accumulated_answers.end(),
                _response.answers.begin(),
                _response.answers.end()
            );

            _response.answers = std::move(accumulated_answers);
        }

        _response.header.id = request.header.id;
        _response.header.is_response = true;
        _response.header.recursion_desired =
            request.header.recursion_desired;
        _response.header.recursion_available = true;

        // This resolver does not perform DNSSEC validation.
        _response.header.authenticated_data = false;

        Resolver::CompletionHandler callback = std::move(handler);

        if (callback) {
            callback(std::move(_response));
        }
    }

    void finish_servfail() {
        if (completed) {
            return;
        }

        completed = true;

        Resolver::CompletionHandler callback = std::move(handler);

        if (callback) {
            callback(make_servfail_response(request));
        }
    }

    UpstreamTransport& transport;
    const RootHints& root_hints;
    std::size_t max_iterations;
    SharedIterationCounter shared_iterations;
    std::size_t resolution_depth;

    DNSMessage request;
    Resolver::CompletionHandler handler;

    DNSName current_zone;
    DNSName current_name;

    std::vector<DNSResourceRecord> accumulated_answers;
    std::vector<DNSName> visited_names;

    EndpointList current_endpoints;
    std::size_t current_endpoint_index{0};

    DNSName pending_referral_zone{"."};
    std::vector<DNSName> pending_name_servers;
    std::size_t pending_name_server_index{0};
    EndpointList resolved_referral_endpoints;

    bool completed{false};
};

}

RecursiveResolver::RecursiveResolver( UpstreamTransport& _transport, const RootHints& _root_hints, std::size_t _max_iterations)
    : transport(_transport),
      root_hints(_root_hints),
      max_iterations(_max_iterations)
{
    if (max_iterations == 0) {
        throw std::invalid_argument(
            "RecursiveResolver max_iterations must be greater than zero"
        );
    }

    if (root_hints.servers().empty()) {
        throw std::invalid_argument(
            "RecursiveResolver requires at least one root server"
        );
    }
}

void RecursiveResolver::async_resolve(DNSMessage _request, CompletionHandler _handler) {
    if (!_handler) {
        throw std::invalid_argument(
            "RecursiveResolver completion handler must not be empty"
        );
    }

    if (_request.questions.size() != 1) {
        DNSMessage response;
        response.header.id = _request.header.id;
        response.header.is_response = true;
        response.header.opcode = _request.header.opcode;
        response.header.recursion_desired = _request.header.recursion_desired;
        response.header.recursion_available = true;
        response.header.response_code = 1;
        response.questions = _request.questions;

        _handler(std::move(response));
        return;
    }

    auto shared_iterations = std::make_shared<std::size_t>(0);

    auto state = std::make_shared<ResolutionState>(
        transport,
        root_hints,
        max_iterations,
        std::move(shared_iterations),
        0,
        std::move(_request),
        std::move(_handler)
    );

    state->start();
}

}