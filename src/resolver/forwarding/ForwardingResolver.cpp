#include "resolver/forwarding/ForwardingResolver.hpp"
#include "dns_codec/DNSMessageCodec.hpp"
#include <stdexcept>
#include <cstddef>
#include <cstdint>
#include <utility>
#include <memory>
#include <mutex>

namespace {

constexpr std::uint8_t RCODE_SERVFAIL = 2;

DNSMessage make_servfail(const DNSMessage& _request) {
    DNSMessage response;

    response.header.id = _request.header.id;
    response.header.is_response = true;
    response.header.opcode = _request.header.opcode;
    response.header.recursion_desired =
        _request.header.recursion_desired;
    response.header.recursion_available = true;
    response.header.response_code = RCODE_SERVFAIL;

    response.questions = _request.questions;

    return response;
}

bool questions_match(const DNSMessage& _request, const DNSMessage& _response) {
    if (_request.questions.size() != _response.questions.size()) {
        return false;
    }

    for (std::size_t i = 0; i < _request.questions.size(); ++i) {
        const auto& request_question = _request.questions[i];
        const auto& response_question = _response.questions[i];

        if (!(request_question.name == response_question.name) ||
            request_question.type != response_question.type ||
            request_question.record_class != response_question.record_class) {
            return false;
        }
    }

    return true;
}

// Shared state guarantees that the completion handler is called
// at most once, even if the transport reports an error and a callback
// is also delivered.
struct CompletionState {
    DNSMessage request;
    resolver::Resolver::CompletionHandler handler;

    std::mutex mutex;
    bool completed{false};

    CompletionState(DNSMessage _request, resolver::Resolver::CompletionHandler _handler)
        : request(std::move(_request)),
          handler(std::move(_handler)) {
    }

    void complete(DNSMessage _response) {
        resolver::Resolver::CompletionHandler callback;

        {
            std::lock_guard lock(mutex);

            if (completed) {
                return;
            }

            completed = true;
            callback = std::move(handler);
        }

        // Invoke user code outside the mutex.
        if (callback) {
            callback(std::move(_response));
        }
    }
};

}

namespace resolver {

ForwardingResolver::ForwardingResolver(UpstreamTransport& _transport, DNSUpstreamEndpoint _upstream) : transport(_transport), upstream(std::move(_upstream)) {

    if (upstream.address.empty()) {
        throw std::invalid_argument(
            "Upstream DNS address cannot be empty."
        );
    }

    if (upstream.port == 0) {
        throw std::invalid_argument(
            "Upstream DNS port cannot be zero."
        );
    }
}

void ForwardingResolver::async_resolve(DNSMessage _request, CompletionHandler _handler) {
    if (!_handler) {
        throw std::invalid_argument(
            "Completion handler cannot be empty."
        );
    }

    const auto request_id = _request.header.id;

    // Keep the original request and callback in shared state.
    // Both the transport callback and the catch block can access it.
    auto state = std::make_shared<CompletionState>(
        std::move(_request),
        std::move(_handler)
    );

    std::vector<std::uint8_t> query;

    try {
        query = dns_codec::encode_message(state->request);
    }
    catch (...) {
        state->complete(make_servfail(state->request));
        return;
    }

    auto completion = [state, request_id](UpstreamResult _result) {
        if (_result.status != UpstreamStatus::success) {
            state->complete(make_servfail(state->request));
            return;
        }

        DNSMessage response;

        try {
            response = dns_codec::decode_message(_result.response);

            if (!response.header.is_response ||
                response.header.opcode != state->request.header.opcode ||
                !questions_match(state->request, response)) {

                state->complete(make_servfail(state->request));
                return;
            }
        }
        catch (...) {
            state->complete(make_servfail(state->request));
            return;
        }

        // Restore the transaction ID expected by the original client.
        response.header.id = request_id;

        // Preserve the client's recursion request.
        response.header.recursion_desired =
            state->request.header.recursion_desired;

        // This resolver offers recursion through its upstream server.
        response.header.recursion_available = true;

        state->complete(std::move(response));
    };

    try {
        transport.async_query(
            upstream,
            std::move(query),
            std::move(completion)
        );
    }
    catch (...) {
        // If the transport throws synchronously, report SERVFAIL.
        // If it already completed the request, complete() does nothing.
        state->complete(make_servfail(state->request));
    }
}

}
