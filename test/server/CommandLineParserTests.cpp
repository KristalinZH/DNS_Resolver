
#include "server/CommandLineParser.hpp"
#include <catch2/catch_test_macros.hpp>
#include <string>
#include <vector>

namespace {

server::ServerConfig parse_arguments(std::vector<std::string> _arguments)
{
    std::vector<char*> argv;

    for (std::string& argument : _arguments) {
        argv.push_back(argument.data());
    }

    server::CommandLineParser parser;

    return parser.parse(
        static_cast<int>(argv.size()),
        argv.data()
    );
}

}

TEST_CASE("CommandLineParser uses recursive mode by default", "[server]")
{
    const auto config = parse_arguments({
        "dns_server"
    });

    REQUIRE(config.mode == server::ResolverMode::recursive);
    REQUIRE(config.listen_address == "127.0.0.1");
    REQUIRE(config.listen_port == 5353);
    REQUIRE(config.upstream_address == "8.8.8.8");
    REQUIRE(config.upstream_port == 53);
    REQUIRE(config.root_hints_path == "config/named.root");
    REQUIRE(config.cache_enabled);
}

TEST_CASE("CommandLineParser parses forwarding mode", "[server]")
{
    const auto config = parse_arguments({
        "dns_server",
        "--mode", "forwarding",
        "--upstream", "1.1.1.1"
    });

    REQUIRE(config.mode == server::ResolverMode::forwarding);
    REQUIRE(config.upstream_address == "1.1.1.1");
    REQUIRE(config.upstream_port == 53);
}

TEST_CASE("CommandLineParser accepts IPv6 upstream addresses", "[server]")
{
    const auto config = parse_arguments({
        "dns_server",
        "--mode", "forwarding",
        "--upstream", "2001:4860:4860::8888"
    });

    REQUIRE(config.mode == server::ResolverMode::forwarding);
    REQUIRE(config.upstream_address == "2001:4860:4860::8888");
}

TEST_CASE("CommandLineParser parses custom upstream port", "[server]")
{
    const auto config = parse_arguments({
        "dns_server",
        "--mode", "forwarding",
        "--upstream", "8.8.8.8",
        "--upstream-port", "5353"
    });

    REQUIRE(config.upstream_port == 5353);
}

TEST_CASE("CommandLineParser parses recursive mode with custom root hints", "[server]")
{
    const auto config = parse_arguments({
        "dns_server",
        "--mode", "recursive",
        "--root-hints", "custom/named.root"
    });

    REQUIRE(config.mode == server::ResolverMode::recursive);
    REQUIRE(config.root_hints_path == "custom/named.root");
}

TEST_CASE("CommandLineParser parses custom listening endpoint", "[server]")
{
    const auto config = parse_arguments({
        "dns_server",
        "--listen-address", "192.168.1.10",
        "--listen-port", "5354"
    });

    REQUIRE(config.listen_address == "192.168.1.10");
    REQUIRE(config.listen_port == 5354);
}

TEST_CASE("CommandLineParser disables cache when requested", "[server]")
{
    const auto config = parse_arguments({
        "dns_server",
        "--no-cache"
    });

    REQUIRE_FALSE(config.cache_enabled);
}

TEST_CASE("CommandLineParser accepts options in different order", "[server]")
{
    const auto config = parse_arguments({
        "dns_server",
        "--listen-port", "5354",
        "--upstream", "8.8.4.4",
        "--mode", "forwarding",
        "--no-cache"
    });

    REQUIRE(config.mode == server::ResolverMode::forwarding);
    REQUIRE(config.upstream_address == "8.8.4.4");
    REQUIRE(config.listen_port == 5354);
    REQUIRE_FALSE(config.cache_enabled);
}

TEST_CASE("CommandLineParser rejects invalid resolver mode", "[server]")
{
    REQUIRE_THROWS_AS(
        parse_arguments({
            "dns_server",
            "--mode", "invalid"
        }),
        std::invalid_argument
    );
}

TEST_CASE("CommandLineParser rejects upstream options in recursive mode", "[server]")
{
    REQUIRE_THROWS_AS(
        parse_arguments({
            "dns_server",
            "--mode", "recursive",
            "--upstream", "8.8.8.8"
        }),
        std::invalid_argument
    );
}

TEST_CASE("CommandLineParser rejects root hints in forwarding mode", "[server]")
{
    REQUIRE_THROWS_AS(
        parse_arguments({
            "dns_server",
            "--mode", "forwarding",
            "--root-hints", "config/named.root"
        }),
        std::invalid_argument
    );
}

TEST_CASE("CommandLineParser rejects invalid ports", "[server]")
{
    SECTION("Port zero")
    {
        REQUIRE_THROWS_AS(
            parse_arguments({
                "dns_server",
                "--listen-port", "0"
            }),
            std::invalid_argument
        );
    }

    SECTION("Port above maximum")
    {
        REQUIRE_THROWS_AS(
            parse_arguments({
                "dns_server",
                "--listen-port", "65536"
            }),
            std::invalid_argument
        );
    }

    SECTION("Non-numeric port")
    {
        REQUIRE_THROWS_AS(
            parse_arguments({
                "dns_server",
                "--upstream-port", "abc",
                "--mode", "forwarding"
            }),
            std::invalid_argument
        );
    }

    SECTION("Port with trailing characters")
    {
        REQUIRE_THROWS_AS(
            parse_arguments({
                "dns_server",
                "--listen-port", "5353abc"
            }),
            std::invalid_argument
        );
    }
}

TEST_CASE("CommandLineParser rejects missing option values", "[server]")
{
    REQUIRE_THROWS_AS(
        parse_arguments({
            "dns_server",
            "--mode"
        }),
        std::invalid_argument
    );

    REQUIRE_THROWS_AS(
        parse_arguments({
            "dns_server",
            "--upstream"
        }),
        std::invalid_argument
    );

    REQUIRE_THROWS_AS(
        parse_arguments({
            "dns_server",
            "--listen-port"
        }),
        std::invalid_argument
    );
}

TEST_CASE("CommandLineParser rejects unknown options", "[server]")
{
    REQUIRE_THROWS_AS(
        parse_arguments({
            "dns_server",
            "--unknown"
        }),
        std::invalid_argument
    );
}

TEST_CASE("CommandLineParser throws HelpRequested for help option", "[server]")
{
    REQUIRE_THROWS_AS(
        parse_arguments({
            "dns_server",
            "--help"
        }),
        server::HelpRequested
    );
}

TEST_CASE("CommandLineParser generates usage information", "[server]")
{
    const std::string help = server::CommandLineParser::usage("dns_server");

    REQUIRE(help.find("--mode") != std::string::npos);
    REQUIRE(help.find("--upstream") != std::string::npos);
    REQUIRE(help.find("--root-hints") != std::string::npos);
    REQUIRE(help.find("--listen-address") != std::string::npos);
    REQUIRE(help.find("--listen-port") != std::string::npos);
    REQUIRE(help.find("--no-cache") != std::string::npos);
    REQUIRE(help.find("--help") != std::string::npos);
}

TEST_CASE("CommandLineParser accepts IPv6 listening addresses", "[server][ipv6]")
{
    const auto config = parse_arguments({
        "dns_server",
        "--listen-address", "::1",
        "--listen-port", "5353"
    });

    REQUIRE(config.listen_address == "::1");
    REQUIRE(config.listen_port == 5353);
}

TEST_CASE("CommandLineParser uses four worker threads by default", "[server]")
{
    const auto config = parse_arguments({
        "dns_server"
    });

    REQUIRE(config.thread_count == 4);
}

TEST_CASE("CommandLineParser parses custom worker thread count", "[server]")
{
    const auto config = parse_arguments({
        "dns_server",
        "--threads", "8"
    });

    REQUIRE(config.thread_count == 8);
}

TEST_CASE("CommandLineParser rejects invalid worker thread counts", "[server]")
{
    SECTION("Zero threads")
    {
        REQUIRE_THROWS_AS(
            parse_arguments({
                "dns_server",
                "--threads", "0"
            }),
            std::invalid_argument
        );
    }

    SECTION("Non-numeric thread count")
    {
        REQUIRE_THROWS_AS(
            parse_arguments({
                "dns_server",
                "--threads", "abc"
            }),
            std::invalid_argument
        );
    }

    SECTION("Thread count with trailing characters")
    {
        REQUIRE_THROWS_AS(
            parse_arguments({
                "dns_server",
                "--threads", "4abc"
            }),
            std::invalid_argument
        );
    }

    SECTION("Missing thread count")
    {
        REQUIRE_THROWS_AS(
            parse_arguments({
                "dns_server",
                "--threads"
            }),
            std::invalid_argument
        );
    }
}