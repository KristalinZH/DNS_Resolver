#include "resolver/DNSRequestHandler.hpp"
#include <stdexcept>
#include <cstdint>
#include <utility>
#include <memory>
#include <mutex>

namespace {

constexpr std::uint8_t OPCODE_QUERY = 0;

constexpr std::uint8_t RCODE_FORMERR = 1;
constexpr std::uint8_t RCODE_SERVFAIL = 2;
constexpr std::uint8_t RCODE_NOTIMP = 4;

DNSMessage make_error_response(const DNSMessage& _request, std::uint8_t _response_code) {
    DNSMessage response;

    response.header.id = _request.header.id;
    response.header.is_response = true;
    response.header.opcode = _request.header.opcode;
    response.header.recursion_desired = _request.header.recursion_desired;

    response.header.recursion_available = true;

    response.header.response_code = _response_code;

    response.questions = _request.questions;

    return response;
}

struct CompletionState {
    DNSMessage request;
    resolver::DNSRequestHandler::CompletionHandler handler;

    std::mutex mutex;
    bool completed{false};

    CompletionState(DNSMessage _request, resolver::DNSRequestHandler::CompletionHandler _handler)
        : request(std::move(_request)),
          handler(std::move(_handler)) {}

    bool complete(DNSMessage _response) {
        resolver::DNSRequestHandler::CompletionHandler callback;

        {
            std::lock_guard lock(mutex);

            if (completed) {
                return false;
            }

            completed = true;
            callback = std::move(handler);
        }

        if (callback) {
            callback(std::move(_response));
        }

        return true;
    }
};

}

namespace resolver {

DNSRequestHandler::DNSRequestHandler(Resolver& _resolver) : resolver(_resolver) {}

void DNSRequestHandler::async_handle( DNSMessage _request, CompletionHandler _handler) {
    if (!_handler) {
        throw std::invalid_argument(
            "Completion handler cannot be empty."
        );
    }

    // A DNS response must not be accepted as a client query.
    if (_request.header.is_response) {
        _handler(make_error_response(_request, RCODE_FORMERR));
        return;
    }

    // Only standard DNS QUERY requests are supported.
    if (_request.header.opcode != OPCODE_QUERY) {
        _handler(make_error_response(_request, RCODE_NOTIMP));
        return;
    }

    // The reserved Z bit must be zero.
    if (_request.header.reserved_bit) {
        _handler(make_error_response(_request, RCODE_FORMERR));
        return;
    }

    // This implementation currently supports exactly one question.
    if (_request.questions.size() != 1) {
        _handler(make_error_response(_request, RCODE_FORMERR));
        return;
    }

    auto state = std::make_shared<CompletionState>(_request,  std::move(_handler));

    try {
        resolver.async_resolve(
            std::move(_request),
            [state](DNSMessage _response) {
                state->complete(std::move(_response));
            }
        );
    }
    catch (...) {
        // If the resolver failed before completing the request,
        // return SERVFAIL to the client.
        //
        // If the callback itself threw, complete() has already
        // marked the request as completed. In that case, rethrow
        // instead of silently swallowing the callback exception.
        if (!state->complete(make_error_response(state->request, RCODE_SERVFAIL))) {
            throw;
        }
    }
}

}
