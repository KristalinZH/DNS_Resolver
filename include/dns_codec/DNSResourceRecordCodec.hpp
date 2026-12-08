#ifndef DNS_RESOURCE_RECORD_CODEC_HPP
#define DNS_RESOURCE_RECORD_CODEC_HPP

#include "dns_protocol/DNSResourceRecord.hpp"
#include <cstddef>
#include <cstdint>
#include <vector>
#include <span>

namespace dns_codec {

struct DecodedDNSResourceRecord {
    DNSResourceRecord record;
    std::size_t next_offset;
};

[[nodiscard]]
std::vector<std::uint8_t> encode_resource_record(
    const DNSResourceRecord& record
);

[[nodiscard]]
DecodedDNSResourceRecord decode_resource_record(
    std::span<const std::uint8_t> packet,
    std::size_t offset
);

}

#endif