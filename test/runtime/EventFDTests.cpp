#include "runtime/EventFD.hpp"
#include <catch2/catch_test_macros.hpp>
#include <type_traits>
#include <cstdint>
#include <utility>

TEST_CASE("EventFD creates a valid file descriptor", "[runtime][eventfd]")
{
    runtime::EventFD event;

    REQUIRE(event.is_open());
    REQUIRE(event.native_handle() >= 0);
}

TEST_CASE("EventFD drain returns zero when no notification exists", "[runtime][eventfd]")
{
    runtime::EventFD event;

    REQUIRE(event.drain() == 0);
}

TEST_CASE("EventFD notify makes a notification available", "[runtime][eventfd]")
{
    runtime::EventFD event;

    event.notify();

    REQUIRE(event.drain() == 1);
}

TEST_CASE("EventFD accumulates multiple notifications", "[runtime][eventfd]")
{
    runtime::EventFD event;

    event.notify();
    event.notify();
    event.notify();

    REQUIRE(event.drain() == 3);
    REQUIRE(event.drain() == 0);
}

TEST_CASE("EventFD can be notified again after draining", "[runtime][eventfd]")
{
    runtime::EventFD event;

    event.notify();
    REQUIRE(event.drain() == 1);

    event.notify();
    REQUIRE(event.drain() == 1);
}

TEST_CASE("EventFD supports move construction", "[runtime][eventfd]")
{
    runtime::EventFD original;

    const int original_fd = original.native_handle();

    runtime::EventFD moved(std::move(original));

    REQUIRE_FALSE(original.is_open());
    REQUIRE(moved.is_open());
    REQUIRE(moved.native_handle() == original_fd);

    moved.notify();
    REQUIRE(moved.drain() == 1);
}

TEST_CASE("EventFD supports move assignment", "[runtime][eventfd]")
{
    runtime::EventFD original;
    runtime::EventFD destination;

    const int original_fd = original.native_handle();

    destination = std::move(original);

    REQUIRE_FALSE(original.is_open());
    REQUIRE(destination.is_open());
    REQUIRE(destination.native_handle() == original_fd);

    destination.notify();
    REQUIRE(destination.drain() == 1);
}

TEST_CASE("EventFD is not copyable", "[runtime][eventfd]")
{
    STATIC_REQUIRE(
        !std::is_copy_constructible_v<runtime::EventFD>
    );

    STATIC_REQUIRE(
        !std::is_copy_assignable_v<runtime::EventFD>
    );
}