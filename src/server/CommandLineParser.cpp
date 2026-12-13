#include "server/CommandLineParser.hpp"
#include <system_error>
#include <string_view>
#include <stdexcept>
#include <charconv>

namespace server {

namespace {

std::uint16_t parse_port(const std::string& _value, const std::string& _option_name) {
    unsigned int parsed_port = 0;

    const char* const begin = _value.data();
    const char* const end = begin + _value.size();

    const auto [parsed_end, error] = std::from_chars(begin, end, parsed_port);

    if (error != std::errc{} || parsed_end != end || parsed_port == 0 || parsed_port > 65535) {
        throw std::invalid_argument(
            "Invalid value for " + _option_name + ": expected a port between 1 and 65535."
        );
    }

    return static_cast<std::uint16_t>(parsed_port);
}


std::size_t parse_thread_count(const std::string& _value) {
    std::size_t parsed_count = 0;

    const char* const begin = _value.data();
    const char* const end = begin + _value.size();

    const auto [parsed_end, error] = std::from_chars(begin, end, parsed_count);

    if (error != std::errc{} || parsed_end != end || parsed_count == 0) {
        throw std::invalid_argument(
            "Invalid value for --threads: "
            "expected a positive integer."
        );
    }

    return parsed_count;
}


std::string get_option_value(int& _index, int _argc, char* _argv[], const std::string& _option_name) {
    if (_index + 1 >= _argc) {
        throw std::invalid_argument(
            "Missing value for " + _option_name + "."
        );
    }

    ++_index;

    const std::string value(_argv[_index]);

    if (value.empty() || value.starts_with("--")) {
        throw std::invalid_argument(
            "Missing value for " + _option_name + "."
        );
    }

    return value;
}

}

ServerConfig CommandLineParser::parse(int _argc, char* _argv[]) const {
    if (_argc < 1 || _argv == nullptr) {
        throw std::invalid_argument(
            "Invalid command-line arguments."
        );
    }

    ServerConfig config;

    bool upstream_address_provided = false;
    bool upstream_port_provided = false;
    bool root_hints_provided = false;

    for (int i = 1; i < _argc; ++i) {
        const std::string_view option(_argv[i]);

        if (option == "--help") {
            throw HelpRequested{};
        }

        if (option == "--mode") {
            const std::string value = get_option_value(i, _argc, _argv, "--mode");

            if (value == "forwarding") {
                config.mode = ResolverMode::forwarding;
            }
            else if (value == "recursive") {
                config.mode = ResolverMode::recursive;
            }
            else {
                throw std::invalid_argument(
                    "Invalid resolver mode: " + value + ". Expected 'forwarding' or 'recursive'."
                );
            }
        }
        else if (option == "--upstream") {
            config.upstream_address = get_option_value(i, _argc, _argv, "--upstream");

            upstream_address_provided = true;
        }
        else if (option == "--upstream-port") {
            const std::string value = get_option_value(i, _argc, _argv, "--upstream-port");

            config.upstream_port = parse_port(value, "--upstream-port");

            upstream_port_provided = true;
        }
        else if (option == "--root-hints") {
            config.root_hints_path = get_option_value(i, _argc, _argv, "--root-hints");

            root_hints_provided = true;
        }
        else if (option == "--listen-address") {
            config.listen_address = get_option_value(i, _argc, _argv, "--listen-address");
        }
        else if (option == "--listen-port") {
            const std::string value = get_option_value(i, _argc, _argv, "--listen-port");

            config.listen_port = parse_port(value, "--listen-port");
        }
        else if (option == "--threads") {
            const std::string value = get_option_value(i, _argc, _argv, "--threads");

            config.thread_count = parse_thread_count(value);
        }
        else if (option == "--no-cache") {
            config.cache_enabled = false;
        }
        else {
            throw std::invalid_argument(
                "Unknown option: " + std::string(option) + ". Use --help to see available options."
            );
        }
    }

    if (config.mode == ResolverMode::recursive && (upstream_address_provided || upstream_port_provided)) {
        throw std::invalid_argument(
            "--upstream and --upstream-port can only be used "
            "with forwarding mode."
        );
    }

    if (config.mode == ResolverMode::forwarding && root_hints_provided) {
        throw std::invalid_argument(
            "--root-hints can only be used with recursive mode."
        );
    }

    return config;
}

std::string CommandLineParser::usage(const std::string& _program_name) {
    return
        "Usage: " + _program_name + " [options]\n\n"
        "Options:\n"
        "  --mode <forwarding|recursive>\n"
        "      Resolver mode (default: recursive).\n\n"
        "  --upstream <IP>\n"
        "      Upstream DNS server address (forwarding mode only).\n\n"
        "  --upstream-port <PORT>\n"
        "      Upstream DNS server port (default: 53).\n\n"
        "  --root-hints <PATH>\n"
        "      Path to the Root Hints file (recursive mode only).\n\n"
        "  --listen-address <IP>\n"
        "      Local address to listen on (default: 127.0.0.1).\n\n"
        "  --listen-port <PORT>\n"
        "      Local DNS server port (default: 5353).\n\n"
        "  --threads <COUNT>\n"
        "      Number of worker threads (default: 4).\n\n"
        "  --no-cache\n"
        "      Disable DNS response caching.\n\n"
        "  --help\n"
        "      Display this help message.\n";
}

}
