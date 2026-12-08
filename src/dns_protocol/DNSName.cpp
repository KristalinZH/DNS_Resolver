#include "dns_protocol/DNSName.hpp"
#include <stdexcept>

namespace {

constexpr std::size_t MAX_LABEL_LENGTH = 63;
constexpr std::size_t MAX_NAME_LENGTH = 255;

char to_lower_ascii(char character) noexcept {
    if (character >= 'A' && character <= 'Z') {
        return static_cast<char>(character - 'A' + 'a');
    }

    return character;
}

bool labelsequal(const std::string& lhs, const std::string& rhs) noexcept {
    if (lhs.size() != rhs.size()) {
        return false;
    }

    for (std::size_t i = 0; i < lhs.size(); ++i) {
        if (to_lower_ascii(lhs[i]) != to_lower_ascii(rhs[i])) {
            return false;
        }
    }

    return true;
}

}

DNSName::DNSName(std::string_view name) {
    if (name.empty()) {
        throw std::invalid_argument("DNS name cannot be empty");
    }

    if (name == ".") {
        return;
    }

    if (name.back() == '.') {
        name.remove_suffix(1);

        if (name.empty() || name.back() == '.') {
            throw std::invalid_argument("Invalid DNS name");
        }
    }

    if (name.empty()) {
        throw std::invalid_argument("Invalid DNS name");
    }

    std::size_t wire_length = 1;
    std::size_t label_start = 0;

    while (label_start < name.size()) {
        const std::size_t dot_position = name.find('.', label_start);

        const std::size_t label_end =
            dot_position == std::string_view::npos
                ? name.size()
                : dot_position;

        const std::size_t label_length = label_end - label_start;

        if (label_length == 0) {
            throw std::invalid_argument("DNS name contains an empty label");
        }

        if (label_length > MAX_LABEL_LENGTH) {
            throw std::invalid_argument("DNS label exceeds 63 octets");
        }

        for (std::size_t i = label_start; i < label_end; ++i) {
            const unsigned char character =
                static_cast<unsigned char>(name[i]);

            if (character < 0x21 || character > 0x7E ||
                character == '\\') {
                throw std::invalid_argument(
                    "DNS label contains an unsupported character"
                );
            }
        }

        wire_length += 1 + label_length;

        if (wire_length > MAX_NAME_LENGTH) {
            throw std::invalid_argument("DNS name exceeds 255 octets");
        }

        labels.emplace_back(name.substr(label_start, label_length));

        if (dot_position == std::string_view::npos) {
            break;
        }

        label_start = dot_position + 1;
    }
}

std::string DNSName::to_string() const {
    if (is_root()) {
        return ".";
    }

    std::string result;

    for (std::size_t i = 0; i < labels.size(); ++i) {
        if (i > 0) {
            result += '.';
        }

        result += labels[i];
    }

    return result;
}

bool DNSName::is_root() const noexcept {
    return labels.empty();
}

std::size_t DNSName::label_count() const noexcept {
    return labels.size();
}

const std::vector<std::string>& DNSName::get_labels() const noexcept {
    return labels;
}

bool DNSName::operator==(const DNSName& other) const noexcept {
    if (labels.size() != other.labels.size()) {
        return false;
    }

    for (std::size_t i = 0; i < labels.size(); ++i) {
        if (!labelsequal(labels[i], other.labels[i])) {
            return false;
        }
    }

    return true;
}

bool DNSName::is_subdomain_of(const DNSName& other) const noexcept {
    if (other.is_root()) {
        return true;
    }

    if (labels.size() < other.labels.size()) {
        return false;
    }

    const std::size_t offset = labels.size() - other.labels.size();

    for (std::size_t i = 0; i < other.labels.size(); ++i) {
        if (!labelsequal(labels[offset + i], other.labels[i])) {
            return false;
        }
    }

    return true;
}
