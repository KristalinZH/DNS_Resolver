#include "dns_codec/DNSHeaderCodec.hpp"
#include <stdexcept>

namespace dns_codec {

namespace {

void write_uint16(std::vector<std::uint8_t>& output, std::uint16_t value) {
    output.push_back(
        static_cast<std::uint8_t>((value >> 8) & 0xFF)
    );

    output.push_back(
        static_cast<std::uint8_t>(value & 0xFF)
    );
}

std::uint16_t read_uint16(std::span<const std::uint8_t> packet,std::size_t offset) {
    if (offset > packet.size() ||
        packet.size() - offset < 2) {
        throw std::invalid_argument(
            "Not enough data to read a 16-bit integer"
        );
    }

    return static_cast<std::uint16_t>(
        (static_cast<std::uint16_t>(packet[offset]) << 8) |
        static_cast<std::uint16_t>(packet[offset + 1])
    );
}

}

std::vector<std::uint8_t> encode_header(const DNSHeader& header) {
    std::vector<std::uint8_t> output;
    output.reserve(12);

    write_uint16(output, header.id);

    std::uint16_t flags = 0;

    flags |= static_cast<std::uint16_t>(
        header.is_response
    ) << 15;

    flags |= static_cast<std::uint16_t>(
        header.opcode & 0x0F
    ) << 11;

    flags |= static_cast<std::uint16_t>(
        header.authoritative_answer
    ) << 10;

    flags |= static_cast<std::uint16_t>(
        header.truncated
    ) << 9;

    flags |= static_cast<std::uint16_t>(
        header.recursion_desired
    ) << 8;

    flags |= static_cast<std::uint16_t>(
        header.recursion_available
    ) << 7;

    flags |= static_cast<std::uint16_t>(
        header.reserved_bit
    ) << 6;

    flags |= static_cast<std::uint16_t>(
        header.authenticated_data
    ) << 5;

    flags |= static_cast<std::uint16_t>(
        header.checking_disabled
    ) << 4;

    flags |= static_cast<std::uint16_t>(
        header.response_code & 0x0F
    );

    write_uint16(output, flags);

    write_uint16(output, header.question_count);
    write_uint16(output, header.answer_count);
    write_uint16(output, header.authority_count);
    write_uint16(output, header.additional_count);

    return output;
}

DNSHeader decode_header(std::span<const std::uint8_t> packet) {
    if (packet.size() < 12) {
        throw std::invalid_argument(
            "DNS packet is too short to contain a header"
        );
    }

    DNSHeader header;

    header.id = read_uint16(packet, 0);

    const std::uint16_t flags = read_uint16(packet, 2);

    header.is_response = (flags & 0x8000) != 0;
    header.opcode = static_cast<std::uint8_t>(
        (flags >> 11) & 0x0F
    );
    header.authoritative_answer = (flags & 0x0400) != 0;
    header.truncated = (flags & 0x0200) != 0;
    header.recursion_desired = (flags & 0x0100) != 0;
    header.recursion_available = (flags & 0x0080) != 0;
    header.reserved_bit = (flags & 0x0040) != 0;
    header.authenticated_data = (flags & 0x0020) != 0;
    header.checking_disabled = (flags & 0x0010) != 0;

    header.response_code = static_cast<std::uint8_t>(
        flags & 0x000F
    );

    header.question_count = read_uint16(packet, 4);
    header.answer_count = read_uint16(packet, 6);
    header.authority_count = read_uint16(packet, 8);
    header.additional_count = read_uint16(packet, 10);

    return header;
}

}
