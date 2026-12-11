#include "resolver/recursive/RootHints.hpp"
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <stdexcept>
#include <fstream>
#include <chrono>
#include <string>
#include <vector>

namespace {

class TemporaryFile {
public:
    explicit TemporaryFile(const std::string& _contents) {
        const auto timestamp =
            std::chrono::steady_clock::now()
                .time_since_epoch()
                .count();

        path = std::filesystem::temp_directory_path() /
            ("root_hints_test_" + std::to_string(timestamp) + ".root");

        std::ofstream file(path);

        if (!file) {
            throw std::runtime_error(
                "Could not create temporary test file."
            );
        }

        file << _contents;
    }

    ~TemporaryFile() {
        std::error_code error;
        std::filesystem::remove(path, error);
    }

    TemporaryFile(const TemporaryFile&) = delete;
    TemporaryFile& operator=(const TemporaryFile&) = delete;

    [[nodiscard]]
    const std::filesystem::path& get_path() const noexcept {
        return path;
    }

private:
    std::filesystem::path path;
};

}

TEST_CASE("RootHints loads IPv4 root server addresses", "[roothints]") {
    TemporaryFile file(
        ". 3600000 IN NS A.ROOT-SERVERS.NET.\n"
        "A.ROOT-SERVERS.NET. 3600000 IN A 198.41.0.4\n"
        "B.ROOT-SERVERS.NET. 3600000 IN A 170.247.170.2\n"
    );

    resolver::RootHints hints(file.get_path());

    const auto& servers = hints.servers();

    REQUIRE(servers.size() == 2);

    REQUIRE(servers[0].name == DNSName("a.root-servers.net"));
    REQUIRE(servers[0].endpoint.address == "198.41.0.4");
    REQUIRE(servers[0].endpoint.port == 53);

    REQUIRE(servers[1].name == DNSName("b.root-servers.net"));
    REQUIRE(servers[1].endpoint.address == "170.247.170.2");
    REQUIRE(servers[1].endpoint.port == 53);
}

TEST_CASE("RootHints loads IPv6 root server addresses", "[roothints]") {
    TemporaryFile file(
        "A.ROOT-SERVERS.NET. 3600000 IN AAAA 2001:503:ba3e::2:30\n"
        "B.ROOT-SERVERS.NET. 3600000 IN AAAA 2801:1b8:10::b\n"
    );

    resolver::RootHints hints(file.get_path());

    const auto& servers = hints.servers();

    REQUIRE(servers.size() == 2);

    REQUIRE(servers[0].name == DNSName("a.root-servers.net"));
    REQUIRE(servers[0].endpoint.address == "2001:503:ba3e::2:30");

    REQUIRE(servers[1].name == DNSName("b.root-servers.net"));
    REQUIRE(servers[1].endpoint.address == "2801:1b8:10::b");

    REQUIRE(servers[0].endpoint.port == 53);
    REQUIRE(servers[1].endpoint.port == 53);
}

TEST_CASE("RootHints loads both IPv4 and IPv6 addresses for the same server", "[roothints]") {
    TemporaryFile file(
        "A.ROOT-SERVERS.NET. 3600000 IN A 198.41.0.4\n"
        "A.ROOT-SERVERS.NET. 3600000 IN AAAA 2001:503:ba3e::2:30\n"
    );

    resolver::RootHints hints(file.get_path());

    const auto& servers = hints.servers();

    REQUIRE(servers.size() == 2);

    REQUIRE(servers[0].name == DNSName("a.root-servers.net"));
    REQUIRE(servers[0].endpoint.address == "198.41.0.4");

    REQUIRE(servers[1].name == DNSName("a.root-servers.net"));
    REQUIRE(servers[1].endpoint.address == "2001:503:ba3e::2:30");
}

TEST_CASE("RootHints ignores comments, blank lines and unsupported record types", "[roothints]") {
    TemporaryFile file(
        "; Root hints test file\n"
        "\n"
        "   ; Another comment\n"
        ". 3600000 IN NS A.ROOT-SERVERS.NET.\n"
        "A.ROOT-SERVERS.NET. 3600000 IN A 198.41.0.4\n"
        "A.ROOT-SERVERS.NET. 3600000 IN AAAA 2001:503:ba3e::2:30\n"
        "example.com. 3600 IN TXT \"ignored record\"\n"
    );

    resolver::RootHints hints(file.get_path());

    const auto& servers = hints.servers();

    REQUIRE(servers.size() == 2);
    REQUIRE(servers[0].endpoint.address == "198.41.0.4");
    REQUIRE(servers[1].endpoint.address == "2001:503:ba3e::2:30");
}

TEST_CASE("RootHints ignores invalid IP addresses", "[roothints]") {
    TemporaryFile file(
        "A.ROOT-SERVERS.NET. 3600000 IN A invalid-ip\n"
        "A.ROOT-SERVERS.NET. 3600000 IN AAAA not-an-ipv6-address\n"
        "B.ROOT-SERVERS.NET. 3600000 IN A 170.247.170.2\n"
    );

    resolver::RootHints hints(file.get_path());

    const auto& servers = hints.servers();

    REQUIRE(servers.size() == 1);
    REQUIRE(servers[0].name == DNSName("b.root-servers.net"));
    REQUIRE(servers[0].endpoint.address == "170.247.170.2");
}

TEST_CASE("RootHints throws when the file does not exist", "[roothints]") {
    const auto path =
        std::filesystem::temp_directory_path() /
        "root_hints_nonexistent_test_file.root";

    std::error_code error;
    std::filesystem::remove(path, error);

    REQUIRE_THROWS_AS(
        resolver::RootHints(path),
        std::runtime_error
    );
}

TEST_CASE("RootHints throws when the file contains no usable addresses", "[roothints]") {
    TemporaryFile file(
        "; Empty root hints file\n"
        ". 3600000 IN NS A.ROOT-SERVERS.NET.\n"
        "A.ROOT-SERVERS.NET. 3600000 IN TXT \"not an address\"\n"
        "B.ROOT-SERVERS.NET. 3600000 IN A invalid-ip\n"
    );

    REQUIRE_THROWS_AS(
        resolver::RootHints(file.get_path()),
        std::runtime_error
    );
}
