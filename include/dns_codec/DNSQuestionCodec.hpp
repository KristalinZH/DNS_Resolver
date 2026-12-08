#ifndef DNS_QUESTION_CODEC_HPP
#define DNS_QUESTION_CODEC_HPP

#include "dns_protocol/DNSQuestion.hpp"
#include <cstddef>
#include <cstdint>
#include <vector>
#include <span>

namespace dns_codec {

struct DecodedDNSQuestion {
    DNSQuestion question;
    std::size_t next_offset;
};

[[nodiscard]]
std::vector<std::uint8_t> encode_question(
    const DNSQuestion& question
);

[[nodiscard]]
DecodedDNSQuestion decode_question(
    std::span<const std::uint8_t> packet,
    std::size_t offset
);

}

#endif
