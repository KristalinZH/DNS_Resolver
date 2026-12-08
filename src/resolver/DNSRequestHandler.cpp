#include "resolver/DNSRequestHandler.hpp"
#include <cstdint>

namespace {

constexpr std::uint8_t OPCODE_QUERY = 0;

constexpr std::uint8_t RCODE_NOERROR = 0;
constexpr std::uint8_t RCODE_FORMERR = 1;
constexpr std::uint8_t RCODE_NOTIMP = 4;

}

namespace resolver {

DNSMessage DNSRequestHandler::handle(const DNSMessage& request) const {
    DNSMessage response;

    response.header.id = request.header.id;
    response.header.is_response = true;

    // We do not support non-standard opcodes yet.
    response.header.opcode = request.header.opcode;

    response.header.recursion_desired = request.header.recursion_desired;

    // This server does not provide recursion yet.
    response.header.recursion_available = false;

    // Copy the original question section into the response.
    response.questions = request.questions;

    // A DNS query must not already be marked as a response.
    if (request.header.is_response) {
        response.header.response_code = RCODE_FORMERR;
        return response;
    }

    // Only standard QUERY requests are supported.
    if (request.header.opcode != OPCODE_QUERY) {
        response.header.response_code = RCODE_NOTIMP;
        return response;
    }

    // This initial implementation supports exactly one question.
    if (request.questions.size() != 1) {
        response.header.response_code = RCODE_FORMERR;
        return response;
    }

    response.header.response_code = RCODE_NOERROR;

    return response;
}

}