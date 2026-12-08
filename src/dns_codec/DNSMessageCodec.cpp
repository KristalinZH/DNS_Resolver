#include "dns_codec/DNSResourceRecordCodec.hpp"
#include "dns_codec/DNSQuestionCodec.hpp"
#include "dns_codec/DNSMessageCodec.hpp"
#include "dns_codec/DNSHeaderCodec.hpp"
#include <stdexcept>
#include <utility>
#include <limits>

namespace dns_codec {

namespace {

void validate_section_size(std::size_t size)
{
    if (size > std::numeric_limits<std::uint16_t>::max()) {
        throw std::invalid_argument(
            "DNS message section contains too many records"
        );
    }
}

}

std::vector<std::uint8_t> encode_message(const DNSMessage& message)
{
    validate_section_size(message.questions.size());
    validate_section_size(message.answers.size());
    validate_section_size(message.authorities.size());
    validate_section_size(message.additionals.size());

    DNSHeader header = message.header;

    header.question_count = static_cast<std::uint16_t>(message.questions.size());

    header.answer_count = static_cast<std::uint16_t>(message.answers.size());

    header.authority_count = static_cast<std::uint16_t>(message.authorities.size());

    header.additional_count = static_cast<std::uint16_t>(message.additionals.size());

    std::vector<std::uint8_t> output = encode_header(header);

    for (const auto& question : message.questions) {
        const auto encoded = encode_question(question);
        output.insert(output.end(), encoded.begin(), encoded.end());
    }

    const auto append_records = [&output](const std::vector<DNSResourceRecord>& records) {
        for (const auto& record : records) {
            const auto encoded = encode_resource_record(record);
            output.insert(output.end(), encoded.begin(), encoded.end());
        }
    };

    append_records(message.answers);
    append_records(message.authorities);
    append_records(message.additionals);

    return output;
}

DNSMessage decode_message(std::span<const std::uint8_t> packet)
{
    DNSMessage message;

    message.header = decode_header(packet);

    std::size_t offset = 12;

    for (std::uint16_t i = 0; i < message.header.question_count; ++i) {
        auto decoded = decode_question(packet, offset);

        offset = decoded.next_offset;
        message.questions.push_back(std::move(decoded.question));
    }

    const auto decode_records = [&packet, &offset](
        std::uint16_t count,
        std::vector<DNSResourceRecord>& records
    ) {
        for (std::uint16_t i = 0; i < count; ++i) {
            auto decoded = decode_resource_record(packet, offset);

            offset = decoded.next_offset;
            records.push_back(std::move(decoded.record));
        }
    };

    decode_records(message.header.answer_count, message.answers);
    decode_records(message.header.authority_count, message.authorities);
    decode_records(message.header.additional_count, message.additionals);

    if (offset != packet.size()) {
        throw std::invalid_argument(
            "DNS message contains unexpected trailing data"
        );
    }

    return message;
}

}