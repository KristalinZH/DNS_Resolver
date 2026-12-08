#ifndef DNS_HEADER_CODEC_HPP
#define DNS_HEADER_CODEC_HPP

#include "dns_protocol/DNSHeader.hpp"
#include <cstdint>
#include <vector>
#include <span>

namespace dns_codec {

[[nodiscard]]
std::vector<std::uint8_t> encode_header(const DNSHeader& header);

[[nodiscard]]
DNSHeader decode_header(
    std::span<const std::uint8_t> packet
);

}

#endif
