#include "dns_protocol/DNSTypes.hpp"
#include <catch2/catch_test_macros.hpp>
#include <type_traits>
#include <cstdint>

TEST_CASE("DNSType uses 16-bit values", "[DNSType]") {
    STATIC_REQUIRE(
        std::is_same_v<
            std::underlying_type_t<DNSType>,
            std::uint16_t
        >
    );
}

TEST_CASE("DNSClass uses 16-bit values", "[DNSClass]") {
    STATIC_REQUIRE(
        std::is_same_v<
            std::underlying_type_t<DNSClass>,
            std::uint16_t
        >
    );
}

TEST_CASE("DNSType has standard numeric values", "[DNSType]") {
    REQUIRE(static_cast<std::uint16_t>(DNSType::A) == 1);
    REQUIRE(static_cast<std::uint16_t>(DNSType::NS) == 2);
    REQUIRE(static_cast<std::uint16_t>(DNSType::CNAME) == 5);
    REQUIRE(static_cast<std::uint16_t>(DNSType::SOA) == 6);
    REQUIRE(static_cast<std::uint16_t>(DNSType::AAAA) == 28);
    REQUIRE(static_cast<std::uint16_t>(DNSType::ANY) == 255);
}

TEST_CASE("DNSClass has standard numeric values", "[DNSClass]") {
    REQUIRE(static_cast<std::uint16_t>(DNSClass::IN) == 1);
    REQUIRE(static_cast<std::uint16_t>(DNSClass::CH) == 3);
    REQUIRE(static_cast<std::uint16_t>(DNSClass::HS) == 4);
    REQUIRE(static_cast<std::uint16_t>(DNSClass::NONE) == 254);
    REQUIRE(static_cast<std::uint16_t>(DNSClass::ANY) == 255);
}

TEST_CASE("Unknown DNS types can be represented", "[DNSType]") {
    const auto unknown = static_cast<DNSType>(65000);

    REQUIRE(static_cast<std::uint16_t>(unknown) == 65000);
}
