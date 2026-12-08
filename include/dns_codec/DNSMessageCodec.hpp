#ifndef DNS_MESSAGE_CODEC_HPP
#define DNS_MESSAGE_CODEC_HPP

#include "dns_protocol/DNSMessage.hpp"
#include <cstdint>
#include <vector>
#include <span>

namespace dns_codec {

[[nodiscard]]
std::vector<std::uint8_t> encode_message(const DNSMessage& message);

[[nodiscard]]
DNSMessage decode_message(std::span<const std::uint8_t> packet);

}

#endif