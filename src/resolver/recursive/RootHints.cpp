#include "resolver/recursive/RootHints.hpp"
#include <system_error>
#include <arpa/inet.h>
#include <stdexcept>
#include <fstream>
#include <sstream>
#include <utility>
#include <cctype>
#include <string>
#include <vector>
#include <array>

namespace {

std::string uppercase(std::string _value) {
    for (char& character : _value) {
        character = static_cast<char>(
            std::toupper(static_cast<unsigned char>(character))
        );
    }

    return _value;
}

bool is_valid_ip_address(const std::string& _address, int _address_family) {
    std::array<unsigned char, 16> binary_address{};

    return inet_pton(
        _address_family,
        _address.c_str(),
        binary_address.data()
    ) == 1;
}

void parse_record(const std::string& _record, bool _owner_omitted, std::string& _previous_owner, std::vector<resolver::RootServer>& _servers) {
    std::istringstream stream(_record);
    std::vector<std::string> tokens;

    std::string token;

    while (stream >> token) {
        tokens.push_back(std::move(token));
    }

    if (tokens.empty()) {
        return;
    }

    // Directives such as $TTL and $ORIGIN are not address records.
    if (tokens[0].starts_with('$')) {
        return;
    }

    std::string owner;
    std::size_t first_field = 0;

    if (_owner_omitted) {
        if (_previous_owner.empty()) {
            return;
        }

        owner = _previous_owner;
    }
    else {
        owner = tokens[0];
        first_field = 1;
        _previous_owner = owner;
    }

    DNSName owner_name = [&]() -> DNSName {
        try {
            return DNSName(owner);
        }
        catch (const std::exception&) {
            // An invalid owner makes this record unusable.
            throw;
        }
    }();

    // Find an A or AAAA record type.
    // TTL and class fields may appear before the record type.
    for (std::size_t i = first_field; i < tokens.size(); ++i) {
        const std::string record_type = uppercase(tokens[i]);

        if (record_type != "A" && record_type != "AAAA") {
            continue;
        }

        if (i + 1 >= tokens.size()) {
            return;
        }

        const std::string& address = tokens[i + 1];

        const int address_family =
            record_type == "A" ? AF_INET : AF_INET6;

        if (!is_valid_ip_address(address, address_family)) {
            return;
        }

        _servers.push_back({
            std::move(owner_name),
            {address, 53}
        });

        return;
    }
}

}

namespace resolver {

RootHints::RootHints(const std::filesystem::path& _file_path) {
    std::ifstream file(_file_path);

    if (!file) {
        throw std::runtime_error(
            "Could not open root hints file: " + _file_path.string()
        );
    }

    std::string line;
    std::string logical_record;
    std::string previous_owner;

    bool owner_omitted = false;
    int parenthesis_depth = 0;

    while (std::getline(file, line)) {
        // Remove comments.
        const std::size_t comment_position = line.find(';');

        if (comment_position != std::string::npos) {
            line.erase(comment_position);
        }

        if (line.find_first_not_of(" \t\r\n") == std::string::npos) {
            continue;
        }

        if (logical_record.empty()) {
            const std::size_t first_character =
                line.find_first_not_of(" \t");

            owner_omitted =
                first_character != 0;
        }

        // Parentheses allow a DNS record to span multiple lines.
        for (char& character : line) {
            if (character == '(') {
                ++parenthesis_depth;
                character = ' ';
            }
            else if (character == ')') {
                --parenthesis_depth;

                if (parenthesis_depth < 0) {
                    parenthesis_depth = 0;
                }

                character = ' ';
            }
        }

        logical_record += line;
        logical_record += ' ';

        if (parenthesis_depth == 0) {
            parse_record(
                logical_record,
                owner_omitted,
                previous_owner,
                root_servers
            );

            logical_record.clear();
        }
    }

    if (file.bad()) {
        throw std::runtime_error(
            "Error while reading root hints file: " + _file_path.string()
        );
    }

    // Process a final record that does not use parentheses.
    if (!logical_record.empty() && parenthesis_depth == 0) {
        parse_record(
            logical_record,
            owner_omitted,
            previous_owner,
            root_servers
        );
    }

    if (root_servers.empty()) {
        throw std::runtime_error(
            "Root hints file contains no usable IPv4 or IPv6 addresses: " +
            _file_path.string()
        );
    }
}

const std::vector<RootServer>& RootHints::servers() const noexcept {
    return root_servers;
}

}
