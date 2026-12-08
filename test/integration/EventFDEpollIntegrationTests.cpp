#include "runtime/EventFD.hpp"
#include "runtime/EpollSelector.hpp"
#include <catch2/catch_test_macros.hpp>
#include <algorithm>
#include <chrono>
#include <thread>

TEST_CASE("EpollSelector detects EventFD notification", "[runtime][eventfd][epoll][integration]")
{
    runtime::EventFD event;
    runtime::EpollSelector selector;

    selector.add(event.native_handle());

    event.notify();

    const auto events = selector.wait(1000);

    REQUIRE(events.size() == 1);

    REQUIRE(events[0].fd == event.native_handle());
    REQUIRE(events[0].readable);
    REQUIRE_FALSE(events[0].writable);
    REQUIRE_FALSE(events[0].error);
    REQUIRE_FALSE(events[0].hangup);

    REQUIRE(event.drain() == 1);
}