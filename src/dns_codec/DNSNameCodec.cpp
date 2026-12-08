#include "dns_codec/DNSNameCodec.hpp"
#include <unordered_set>
#include <stdexcept>
#include <string>

namespace dns_codec {

std::vector<std::uint8_t> encode_name(const DNSName& name) {
    std::vector<std::uint8_t> encoded;

    for (const std::string& label : name.get_labels()) {
        encoded.push_back(
            static_cast<std::uint8_t>(label.size())
        );

        for (unsigned char character : label) {
            encoded.push_back(character);
        }
    }

    encoded.push_back(0);

    return encoded;
}

// DecodedDNSName decode_name(std::span<const std::uint8_t> packet, std::size_t offset) {
//     if (offset >= packet.size()) {
//         throw std::invalid_argument(
//             "DNS name offset is outside the packet"
//         );
//     }

//     std::string decoded_name;

//     std::size_t position = offset;
//     std::size_t wire_length = 1;

//     while (true) {
//         if (position >= packet.size()) {
//             throw std::invalid_argument(
//                 "Unexpected end of packet while decoding DNS name"
//             );
//         }

//         const std::uint8_t label_length = packet[position++];

//         if (label_length == 0) {
//             break;
//         }

//         if ((label_length & 0xC0) != 0) {
//             throw std::invalid_argument(
//                 "DNS compression is not supported yet"
//             );
//         }

//         if (label_length > 63) {
//             throw std::invalid_argument(
//                 "DNS label exceeds the maximum length"
//             );
//         }

//         wire_length += 1 + label_length;

//         if (wire_length > 255) {
//             throw std::invalid_argument(
//                 "DNS name exceeds the maximum wire length"
//             );
//         }

//         if (position + label_length > packet.size()) {
//             throw std::invalid_argument(
//                 "DNS label extends beyond the packet boundary"
//             );
//         }

//         if (!decoded_name.empty()) {
//             decoded_name.push_back('.');
//         }

//         for (std::size_t i = 0; i < label_length; ++i) {
//             const unsigned char character = packet[position++];

//             if (character < 0x21 || character > 0x7E ||
//                 character == '\\' || character == '.') {
//                 throw std::invalid_argument(
//                     "DNS label contains unsupported presentation characters"
//                 );
//             }

//             decoded_name.push_back(
//                 static_cast<char>(character)
//             );
//         }
//     }

//     return {
//         DNSName{decoded_name.empty() ? "." : decoded_name},
//         position
//     };
// }


DecodedDNSName decode_name(std::span<const std::uint8_t> packet, std::size_t offset) {
    if (offset >= packet.size()) {
        throw std::invalid_argument(
            "DNS name offset is outside the packet"
        );
    }

    std::string decoded_name;

    std::size_t position = offset;
    std::size_t next_offset = 0;
    std::size_t wire_length = 1;

    bool jumped = false;

    std::unordered_set<std::size_t> visited;

    while (true) {
        if (position >= packet.size()) {
            throw std::invalid_argument(
                "Unexpected end of packet while decoding DNS name"
            );
        }

        if (!visited.insert(position).second) {
            throw std::invalid_argument(
                "DNS compression pointer loop detected"
            );
        }

        const std::uint8_t length = packet[position];

        const std::uint8_t prefix = length & 0xC0;

        if (prefix == 0xC0) {
            if (position + 1 >= packet.size()) {
                throw std::invalid_argument(
                    "Incomplete DNS compression pointer"
                );
            }

            const std::size_t pointer =
                (static_cast<std::size_t>(length & 0x3F) << 8) |
                packet[position + 1];

            if (pointer >= position || pointer >= packet.size()) {
                throw std::invalid_argument(
                    "Invalid DNS compression pointer target"
                );
            }

            if (!jumped) {
                next_offset = position + 2;
                jumped = true;
            }

            position = pointer;
            continue;
        }

        if (prefix != 0) {
            throw std::invalid_argument(
                "Reserved DNS label encoding encountered"
            );
        }

        ++position;

        if (length == 0) {
            if (!jumped) {
                next_offset = position;
            }

            break;
        }

        if (length > 63) {
            throw std::invalid_argument(
                "DNS label exceeds the maximum length"
            );
        }

        wire_length += 1 + length;

        if (wire_length > 255) {
            throw std::invalid_argument(
                "DNS name exceeds the maximum wire length"
            );
        }

        if (static_cast<std::size_t>(length) > packet.size() - position) {
            throw std::invalid_argument(
                "DNS label extends beyond the packet boundary"
            );
        }

        if (!decoded_name.empty()) {
            decoded_name.push_back('.');
        }

        for (std::size_t i = 0; i < length; ++i) {
            const unsigned char character = packet[position++];

            if (character < 0x21 || character > 0x7E ||
                character == '\\' || character == '.') {
                throw std::invalid_argument(
                    "DNS label contains unsupported presentation characters"
                );
            }

            decoded_name.push_back(
                static_cast<char>(character)
            );
        }
    }

    return {
        DNSName{decoded_name.empty() ? "." : decoded_name},
        next_offset
    };
}


}
