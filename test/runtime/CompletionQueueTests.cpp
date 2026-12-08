#include "runtime/CompletionQueue.hpp"
#include <catch2/catch_test_macros.hpp>
#include <type_traits>
#include <cstdint>
#include <utility>
#include <vector>

TEST_CASE("CompletionQueue stores and retrieves a completion", "[runtime][completion_queue]")
{
    runtime::CompletionQueue completions;

    runtime::DatagramCompletion completion{
        {"127.0.0.1", 5353},
        {0x12, 0x34, 0x81, 0x80}
    };

    completions.push(std::move(completion));

    auto result = completions.pop();

    REQUIRE(result.has_value());
    REQUIRE(result->destination.address == "127.0.0.1");
    REQUIRE(result->destination.port == 5353);
    REQUIRE(result->payload.size() == 4);
    REQUIRE(result->payload[0] == 0x12);
    REQUIRE(result->payload[1] == 0x34);
}

TEST_CASE("CompletionQueue preserves FIFO order", "[runtime][completion_queue]")
{
    runtime::CompletionQueue completions;

    completions.push({
        {"127.0.0.1", 1001},
        {0x01}
    });

    completions.push({
        {"127.0.0.1", 1002},
        {0x02}
    });

    auto first = completions.try_pop();
    auto second = completions.try_pop();

    REQUIRE(first.has_value());
    REQUIRE(second.has_value());

    REQUIRE(first->destination.port == 1001);
    REQUIRE(second->destination.port == 1002);
}

TEST_CASE("CompletionQueue can be closed", "[runtime][completion_queue]")
{
    runtime::CompletionQueue completions;

    completions.push({
        {"127.0.0.1", 5353},
        {0x01}
    });

    completions.close();

    auto result = completions.pop();

    REQUIRE(result.has_value());
    REQUIRE(result->payload[0] == 0x01);

    REQUIRE_FALSE(completions.pop().has_value());
}

TEST_CASE("CompletionQueue is based on WorkQueue", "[runtime][completion_queue]")
{
    STATIC_REQUIRE(
        std::is_same_v<
            runtime::CompletionQueue,
            runtime::WorkQueue<runtime::DatagramCompletion>
        >
    );
}