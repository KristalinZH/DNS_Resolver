#include "dns_protocol/DNSName.hpp"
#include <catch2/catch_test_macros.hpp>
#include <stdexcept>
#include <string>

TEST_CASE("DNSName creates valid names", "[DNSName]") {
    DNSName name{"www.example.com"};

    REQUIRE(name.to_string() == "www.example.com");
    REQUIRE(name.label_count() == 3);
    REQUIRE_FALSE(name.is_root());
}

TEST_CASE("DNSName accepts a trailing dot", "[DNSName]") {
    DNSName without_dot{"www.example.com"};
    DNSName with_dot{"www.example.com."};

    REQUIRE(without_dot == with_dot);
    REQUIRE(with_dot.to_string() == "www.example.com");
}

TEST_CASE("DNSName handles the root name", "[DNSName]") {
    DNSName root{"."};

    REQUIRE(root.is_root());
    REQUIRE(root.label_count() == 0);
    REQUIRE(root.to_string() == ".");
}

TEST_CASE("DNSName compares names case-insensitively", "[DNSName]") {
    DNSName first{"Example.COM"};
    DNSName second{"example.com"};

    REQUIRE(first == second);
}

TEST_CASE("DNSName accepts underscores", "[DNSName]") {
    DNSName name{"_sip._tcp.example.com"};

    REQUIRE(name.label_count() == 4);
}

TEST_CASE("DNSName identifies subdomains", "[DNSName]") {
    DNSName parent{"example.com"};
    DNSName child{"www.example.com"};
    DNSName same{"EXAMPLE.COM"};
    DNSName unrelated{"notexample.com"};

    REQUIRE(child.is_subdomain_of(parent));
    REQUIRE(parent.is_subdomain_of(parent));
    REQUIRE(same.is_subdomain_of(parent));
    REQUIRE_FALSE(unrelated.is_subdomain_of(parent));
}

TEST_CASE("Root is a parent of every DNS name", "[DNSName]") {
    DNSName root{"."};
    DNSName name{"www.example.com"};

    REQUIRE(name.is_subdomain_of(root));
    REQUIRE(root.is_subdomain_of(root));
}

TEST_CASE("DNSName rejects invalid names", "[DNSName]") {
    REQUIRE_THROWS_AS(DNSName{""}, std::invalid_argument);
    REQUIRE_THROWS_AS(DNSName{"a..com"}, std::invalid_argument);
    REQUIRE_THROWS_AS(DNSName{"a.."}, std::invalid_argument);
    REQUIRE_THROWS_AS(DNSName{"a b.com"}, std::invalid_argument);
    REQUIRE_THROWS_AS(DNSName{"a\\046b.com"}, std::invalid_argument);
}

TEST_CASE("DNSName enforces the maximum label length", "[DNSName]") {
    const std::string valid_label(63, 'a');
    const std::string invalid_label(64, 'a');

    REQUIRE_NOTHROW(DNSName{valid_label});
    REQUIRE_THROWS_AS(
        DNSName{invalid_label},
        std::invalid_argument
    );
}

TEST_CASE("DNSName enforces the maximum wire length", "[DNSName]") {
    // 3 labels of 63 octets and one label of 61 octets:
    // 64 + 64 + 64 + 62 + 1 = 255 octets.
    const std::string valid_name =
        std::string(63, 'a') + "." +
        std::string(63, 'b') + "." +
        std::string(63, 'c') + "." +
        std::string(61, 'd');
    
    // Add 1 octec to the last label:
    // total wire length becomes 256 octets.
    const std::string invalid_name =
        std::string(63, 'a') + "." +
        std::string(63, 'b') + "." +
        std::string(63, 'c') + "." +
        std::string(62, 'd');

    REQUIRE_NOTHROW(DNSName{valid_name});
    REQUIRE_THROWS_AS(
        DNSName{invalid_name},
        std::invalid_argument
    );
}
