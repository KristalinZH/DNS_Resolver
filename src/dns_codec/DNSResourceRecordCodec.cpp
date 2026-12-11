// #include "dns_codec/DNSResourceRecordCodec.hpp"
// #include "dns_codec/DNSNameCodec.hpp"
// #include <stdexcept>
// #include <utility>
// #include <limits>

// namespace dns_codec {

// namespace {

// void write_uint16(std::vector<std::uint8_t>& output, std::uint16_t value) {
//     output.push_back(static_cast<std::uint8_t>((value >> 8) & 0xFF));
//     output.push_back(static_cast<std::uint8_t>(value & 0xFF));
// }

// void write_uint32(std::vector<std::uint8_t>& output, std::uint32_t value) {
//     output.push_back(static_cast<std::uint8_t>((value >> 24) & 0xFF));
//     output.push_back(static_cast<std::uint8_t>((value >> 16) & 0xFF));
//     output.push_back(static_cast<std::uint8_t>((value >> 8) & 0xFF));
//     output.push_back(static_cast<std::uint8_t>(value & 0xFF));
// }

// std::uint16_t read_uint16(std::span<const std::uint8_t> packet, std::size_t offset) {
//     if (offset > packet.size() || packet.size() - offset < 2) {
//         throw std::invalid_argument("Truncated DNS resource record");
//     }

//     return static_cast<std::uint16_t>(
//         (static_cast<std::uint16_t>(packet[offset]) << 8) |
//         static_cast<std::uint16_t>(packet[offset + 1])
//     );
// }

// std::uint32_t read_uint32(std::span<const std::uint8_t> packet,std::size_t offset) {
//     if (offset > packet.size() || packet.size() - offset < 4) {
//         throw std::invalid_argument("Truncated DNS resource record");
//     }

//     return
//         (static_cast<std::uint32_t>(packet[offset]) << 24) |
//         (static_cast<std::uint32_t>(packet[offset + 1]) << 16) |
//         (static_cast<std::uint32_t>(packet[offset + 2]) << 8) |
//         static_cast<std::uint32_t>(packet[offset + 3]);
// }

// // Decodes domain-name RDATA while the original DNS packet is available.
// // The returned bytes contain an uncompressed, standalone DNS name.
// std::vector<std::uint8_t> decode_name_rdata(std::span<const std::uint8_t> packet, std::size_t offset, std::size_t rdlength) {
//     const std::size_t expected_end = offset + rdlength;

//     const DecodedDNSName decoded = decode_name(packet, offset);

//     if (decoded.next_offset != expected_end) {
//         throw std::invalid_argument(
//             "Invalid domain-name RDATA length"
//         );
//     }

//     return encode_name(decoded.name);
// }

// bool contains_domain_name_rdata(DNSType type) {
//     switch (type) {
//         case DNSType::NS:
//         case DNSType::CNAME:
//         case DNSType::PTR:
//             return true;

//         default:
//             return false;
//     }
// }

// }

// std::vector<std::uint8_t> encode_resource_record(const DNSResourceRecord& record) {
//     if (record.rdata.size() > std::numeric_limits<std::uint16_t>::max()) {
//         throw std::invalid_argument("DNS RDATA exceeds maximum length");
//     }

//     std::vector<std::uint8_t> output = encode_name(record.name);

//     write_uint16(
//         output,
//         static_cast<std::uint16_t>(record.type)
//     );

//     write_uint16(
//         output,
//         static_cast<std::uint16_t>(record.record_class)
//     );

//     write_uint32(output, record.ttl);

//     write_uint16(
//         output,
//         static_cast<std::uint16_t>(record.rdata.size())
//     );

//     output.insert(
//         output.end(),
//         record.rdata.begin(),
//         record.rdata.end()
//     );

//     return output;
// }

// DecodedDNSResourceRecord decode_resource_record(std::span<const std::uint8_t> packet, std::size_t offset) {
//     const DecodedDNSName decoded_name = decode_name(packet, offset);

//     const std::size_t type_offset = decoded_name.next_offset;

//     const std::uint16_t type_value = read_uint16(packet, type_offset);
//     const std::uint16_t class_value = read_uint16(packet, type_offset + 2);

//     const std::uint32_t ttl = read_uint32(packet, type_offset + 4);
//     const std::uint16_t rdlength = read_uint16(packet, type_offset + 8);

//     const std::size_t rdata_offset = type_offset + 10;

//     if (rdata_offset > packet.size() ||
//         packet.size() - rdata_offset < rdlength) {
//         throw std::invalid_argument("DNS RDATA extends beyond packet");
//     }

//     const DNSType type = static_cast<DNSType>(type_value);

//     std::vector<std::uint8_t> rdata;

//     if (contains_domain_name_rdata(type)) {
//         rdata = decode_name_rdata(
//             packet,
//             rdata_offset,
//             rdlength
//         );
//     } else {
//         rdata.assign(
//             packet.begin() + rdata_offset,
//             packet.begin() + rdata_offset + rdlength
//         );
//     }

//     DNSResourceRecord record{
//         decoded_name.name,
//         type,
//         static_cast<DNSClass>(class_value),
//         ttl,
//         std::move(rdata)
//     };

//     return {
//         std::move(record),
//         rdata_offset + rdlength
//     };
// }

// }



#include "dns_codec/DNSResourceRecordCodec.hpp"
#include "dns_codec/DNSNameCodec.hpp"
#include <stdexcept>
#include <utility>
#include <limits>

namespace dns_codec {

namespace {

void write_uint16(std::vector<std::uint8_t>& output, std::uint16_t value) {
    output.push_back(static_cast<std::uint8_t>((value >> 8) & 0xFF));
    output.push_back(static_cast<std::uint8_t>(value & 0xFF));
}

void write_uint32(std::vector<std::uint8_t>& output, std::uint32_t value) {
    output.push_back(static_cast<std::uint8_t>((value >> 24) & 0xFF));
    output.push_back(static_cast<std::uint8_t>((value >> 16) & 0xFF));
    output.push_back(static_cast<std::uint8_t>((value >> 8) & 0xFF));
    output.push_back(static_cast<std::uint8_t>(value & 0xFF));
}

std::uint16_t read_uint16(std::span<const std::uint8_t> packet, std::size_t offset) {
    if (offset > packet.size() ||
        packet.size() - offset < 2) {
        throw std::invalid_argument(
            "Truncated DNS resource record"
        );
    }

    return static_cast<std::uint16_t>(
        (static_cast<std::uint16_t>(packet[offset]) << 8) |
        static_cast<std::uint16_t>(packet[offset + 1])
    );
}

std::uint32_t read_uint32(std::span<const std::uint8_t> packet, std::size_t offset) {
    if (offset > packet.size() ||
        packet.size() - offset < 4) {
        throw std::invalid_argument(
            "Truncated DNS resource record"
        );
    }

    return
        (static_cast<std::uint32_t>(packet[offset]) << 24) |
        (static_cast<std::uint32_t>(packet[offset + 1]) << 16) |
        (static_cast<std::uint32_t>(packet[offset + 2]) << 8) |
        static_cast<std::uint32_t>(packet[offset + 3]);
}

// Decodes one domain name and returns its standalone wire representation.
// Compression pointers are resolved using the original DNS packet.
std::vector<std::uint8_t> decode_name_rdata(std::span<const std::uint8_t> packet, std::size_t offset, std::size_t limit) {
    if (offset >= limit) {
        throw std::invalid_argument(
            "Missing domain name in DNS RDATA"
        );
    }

    const DecodedDNSName decoded = decode_name(packet, offset);

    if (decoded.next_offset > limit) {
        throw std::invalid_argument(
            "Domain name exceeds DNS RDATA boundary"
        );
    }

    return encode_name(decoded.name);
}

// NS, CNAME and PTR contain one domain name.
std::vector<std::uint8_t> decode_single_name_rdata(std::span<const std::uint8_t> packet, std::size_t offset, std::size_t end) {
    const DecodedDNSName decoded = decode_name(packet, offset);

    if (decoded.next_offset != end) {
        throw std::invalid_argument(
            "Invalid domain-name RDATA length"
        );
    }

    return encode_name(decoded.name);
}

// MX contains:
// PREFERENCE (2 bytes) + EXCHANGE (domain name).
std::vector<std::uint8_t> decode_mx_rdata(std::span<const std::uint8_t> packet, std::size_t offset, std::size_t end) {
    if (end - offset < 3) {
        throw std::invalid_argument(
            "Invalid MX RDATA length"
        );
    }

    std::vector<std::uint8_t> result(
        packet.begin() + offset,
        packet.begin() + offset + 2
    );

    const auto exchange = decode_name_rdata(
        packet,
        offset + 2,
        end
    );

    const DecodedDNSName decoded = decode_name(
        packet,
        offset + 2
    );

    if (decoded.next_offset != end) {
        throw std::invalid_argument(
            "Invalid MX domain-name length"
        );
    }

    result.insert(
        result.end(),
        exchange.begin(),
        exchange.end()
    );

    return result;
}

// SOA contains:
// MNAME + RNAME + SERIAL + REFRESH + RETRY + EXPIRE + MINIMUM.
// The last five fields occupy exactly 20 bytes.
std::vector<std::uint8_t> decode_soa_rdata(std::span<const std::uint8_t> packet, std::size_t offset, std::size_t end) {
    const DecodedDNSName mname = decode_name(packet, offset);

    if (mname.next_offset >= end) {
        throw std::invalid_argument(
            "Missing SOA RNAME"
        );
    }

    const DecodedDNSName rname = decode_name(
        packet,
        mname.next_offset
    );

    if (rname.next_offset > end ||
        end - rname.next_offset != 20) {
        throw std::invalid_argument(
            "Invalid SOA RDATA length"
        );
    }

    std::vector<std::uint8_t> result = encode_name(mname.name);

    const auto encoded_rname = encode_name(rname.name);

    result.insert(
        result.end(),
        encoded_rname.begin(),
        encoded_rname.end()
    );

    result.insert(
        result.end(),
        packet.begin() + rname.next_offset,
        packet.begin() + end
    );

    return result;
}

// SRV contains:
// PRIORITY (2) + WEIGHT (2) + PORT (2) + TARGET (domain name).
std::vector<std::uint8_t> decode_srv_rdata(std::span<const std::uint8_t> packet, std::size_t offset, std::size_t end) {
    if (end - offset < 7) {
        throw std::invalid_argument(
            "Invalid SRV RDATA length"
        );
    }

    std::vector<std::uint8_t> result(
        packet.begin() + offset,
        packet.begin() + offset + 6
    );

    const DecodedDNSName target = decode_name(
        packet,
        offset + 6
    );

    if (target.next_offset != end) {
        throw std::invalid_argument(
            "Invalid SRV target length"
        );
    }

    const auto encoded_target = encode_name(target.name);

    result.insert(
        result.end(),
        encoded_target.begin(),
        encoded_target.end()
    );

    return result;
}

std::vector<std::uint8_t> decode_rdata(std::span<const std::uint8_t> packet, std::size_t offset, std::size_t end, DNSType type) {
    switch (type) {
        case DNSType::NS:
        case DNSType::CNAME:
        case DNSType::PTR:
            return decode_single_name_rdata(
                packet,
                offset,
                end
            );

        case DNSType::MX:
            return decode_mx_rdata(
                packet,
                offset,
                end
            );

        case DNSType::SOA:
            return decode_soa_rdata(
                packet,
                offset,
                end
            );

        case DNSType::SRV:
            return decode_srv_rdata(
                packet,
                offset,
                end
            );

        default:
            return std::vector<std::uint8_t>(
                packet.begin() + offset,
                packet.begin() + end
            );
    }
}

}

std::vector<std::uint8_t> encode_resource_record(const DNSResourceRecord& record) {
    if (record.rdata.size() >
        std::numeric_limits<std::uint16_t>::max()) {
        throw std::invalid_argument(
            "DNS RDATA exceeds maximum length"
        );
    }

    std::vector<std::uint8_t> output = encode_name(record.name);

    write_uint16(
        output,
        static_cast<std::uint16_t>(record.type)
    );

    write_uint16(
        output,
        static_cast<std::uint16_t>(record.record_class)
    );

    write_uint32(output, record.ttl);

    write_uint16(
        output,
        static_cast<std::uint16_t>(record.rdata.size())
    );

    output.insert(
        output.end(),
        record.rdata.begin(),
        record.rdata.end()
    );

    return output;
}

DecodedDNSResourceRecord decode_resource_record(std::span<const std::uint8_t> packet, std::size_t offset) {
    const DecodedDNSName decoded_name = decode_name(
        packet,
        offset
    );

    const std::size_t type_offset = decoded_name.next_offset;

    const std::uint16_t type_value = read_uint16(
        packet,
        type_offset
    );

    const std::uint16_t class_value = read_uint16(
        packet,
        type_offset + 2
    );

    const std::uint32_t ttl = read_uint32(
        packet,
        type_offset + 4
    );

    const std::uint16_t rdlength = read_uint16(
        packet,
        type_offset + 8
    );

    const std::size_t rdata_offset = type_offset + 10;

    if (rdata_offset > packet.size() ||
        packet.size() - rdata_offset < rdlength) {
        throw std::invalid_argument(
            "DNS RDATA extends beyond packet"
        );
    }

    const std::size_t rdata_end = rdata_offset + rdlength;

    const DNSType type = static_cast<DNSType>(type_value);

    std::vector<std::uint8_t> rdata = decode_rdata(
        packet,
        rdata_offset,
        rdata_end,
        type
    );

    DNSResourceRecord record{
        decoded_name.name,
        type,
        static_cast<DNSClass>(class_value),
        ttl,
        std::move(rdata)
    };

    return {
        std::move(record),
        rdata_end
    };
}

}
