#include "runtime/EventFD.hpp"
#include "runtime/EpollSelector.hpp"
#include "runtime/CompletionQueue.hpp"
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <thread>

TEST_CASE("Worker thread wakes epoll after publishing a completion", "[integration][runtime][concurrency]")
{
    runtime::EventFD event;
    runtime::EpollSelector selector;
    runtime::CompletionQueue completions;

    selector.add(event.native_handle());

    std::jthread worker([&completions, &event] {
        std::this_thread::sleep_for(
            std::chrono::milliseconds(50)
        );

        completions.push({
            {"127.0.0.1", 5353},
            {0x12, 0x34, 0x81, 0x80}
        });

        event.notify();
    });

    const auto events = selector.wait(1000);

    worker.join();

    REQUIRE(events.size() == 1);
    REQUIRE(events[0].fd == event.native_handle());
    REQUIRE(events[0].readable);
    REQUIRE_FALSE(events[0].error);
    REQUIRE_FALSE(events[0].hangup);

    REQUIRE(event.drain() == 1);

    auto completion = completions.try_pop();

    REQUIRE(completion.has_value());
    REQUIRE(completion->destination.address == "127.0.0.1");
    REQUIRE(completion->destination.port == 5353);
    REQUIRE(completion->payload.size() == 4);
    REQUIRE(completion->payload[0] == 0x12);
    REQUIRE(completion->payload[1] == 0x34);
}