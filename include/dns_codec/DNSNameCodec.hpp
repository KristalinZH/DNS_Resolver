#ifndef DNS_NAME_CODEC_HPP
#define DNS_NAME_CODEC_HPP

#include "dns_protocol/DNSName.hpp"
#include <cstddef>
#include <cstdint>
#include <vector>
#include <span>

namespace dns_codec {

struct DecodedDNSName {
    DNSName name;
    std::size_t next_offset;
};

[[nodiscard]]
std::vector<std::uint8_t> encode_name(const DNSName& name);

[[nodiscard]]
DecodedDNSName decode_name(
    std::span<const std::uint8_t> packet,
    std::size_t offset
);

}

#endif
