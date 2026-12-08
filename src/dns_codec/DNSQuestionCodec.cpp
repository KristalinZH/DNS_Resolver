#include "dns_codec/DNSQuestionCodec.hpp"
#include "dns_codec/DNSNameCodec.hpp"
#include <stdexcept>
#include <utility>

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

std::uint16_t read_uint16(std::span<const std::uint8_t> packet, std::size_t offset) {
    if (offset > packet.size() ||
        packet.size() - offset < 2) {
        throw std::invalid_argument(
            "Not enough data to read DNS question field"
        );
    }

    return static_cast<std::uint16_t>(
        (static_cast<std::uint16_t>(packet[offset]) << 8) | static_cast<std::uint16_t>(packet[offset + 1])
    );
}

}

std::vector<std::uint8_t> encode_question(const DNSQuestion& question) {
    std::vector<std::uint8_t> output = encode_name(question.name);

    write_uint16(
        output,
        static_cast<std::uint16_t>(question.type)
    );

    write_uint16(
        output,
        static_cast<std::uint16_t>(question.record_class)
    );

    return output;
}

DecodedDNSQuestion decode_question(std::span<const std::uint8_t> packet, std::size_t offset) {
    const DecodedDNSName decoded_name = decode_name(packet, offset);

    const std::uint16_t type_value = read_uint16(packet, decoded_name.next_offset);

    const std::uint16_t class_value = read_uint16(packet, decoded_name.next_offset + 2);

    DNSQuestion question{
        decoded_name.name,
        static_cast<DNSType>(type_value),
        static_cast<DNSClass>(class_value)
    };

    return {
        std::move(question),
        decoded_name.next_offset + 4
    };
}

}
