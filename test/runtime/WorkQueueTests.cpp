#include "runtime/WorkQueue.hpp"
#include <catch2/catch_test_macros.hpp>
#include <stdexcept>
#include <vector>
#include <atomic>
#include <chrono>
#include <future>
#include <thread>

using namespace std::chrono_literals;

TEST_CASE("WorkQueue accepts and returns tasks", "[runtime][work-queue]")
{
    runtime::WorkQueue<int> queue;

    queue.push(42);

    const auto task = queue.try_pop();

    REQUIRE(task.has_value());
    REQUIRE(*task == 42);
}

TEST_CASE("WorkQueue returns tasks in FIFO order", "[runtime][work-queue]")
{
    runtime::WorkQueue<int> queue;

    queue.push(1);
    queue.push(2);
    queue.push(3);

    REQUIRE(*queue.pop() == 1);
    REQUIRE(*queue.pop() == 2);
    REQUIRE(*queue.pop() == 3);
}

TEST_CASE("WorkQueue try_pop does not block when empty", "[runtime][work-queue]")
{
    runtime::WorkQueue<int> queue;

    const auto task = queue.try_pop();

    REQUIRE_FALSE(task.has_value());
}

TEST_CASE("WorkQueue pop waits until a task becomes available", "[runtime][work-queue]")
{
    runtime::WorkQueue<int> queue;

    auto future = std::async(
        std::launch::async,
        [&queue] {
            return queue.pop();
        }
    );

    REQUIRE(
        future.wait_for(50ms) == std::future_status::timeout
    );

    queue.push(123);

    REQUIRE(
        future.wait_for(1s) == std::future_status::ready
    );

    const auto task = future.get();

    REQUIRE(task.has_value());
    REQUIRE(*task == 123);
}

TEST_CASE("WorkQueue close wakes waiting consumers", "[runtime][work-queue]")
{
    runtime::WorkQueue<int> queue;

    auto future = std::async(
        std::launch::async,
        [&queue] {
            return queue.pop();
        }
    );

    REQUIRE(
        future.wait_for(50ms) == std::future_status::timeout
    );

    queue.close();

    REQUIRE(
        future.wait_for(1s) == std::future_status::ready
    );

    REQUIRE_FALSE(future.get().has_value());
}

TEST_CASE("WorkQueue drains remaining tasks after close", "[runtime][work-queue]")
{
    runtime::WorkQueue<int> queue;

    queue.push(10);
    queue.push(20);

    queue.close();

    REQUIRE(*queue.pop() == 10);
    REQUIRE(*queue.pop() == 20);

    REQUIRE_FALSE(queue.pop().has_value());
}

TEST_CASE("WorkQueue rejects tasks after close", "[runtime][work-queue]")
{
    runtime::WorkQueue<int> queue;

    queue.close();

    REQUIRE_THROWS_AS(
        queue.push(42),
        std::logic_error
    );
}

TEST_CASE("WorkQueue supports multiple producers", "[runtime][work-queue]")
{
    runtime::WorkQueue<int> queue;

    constexpr int producer_count = 4;
    constexpr int tasks_per_producer = 100;

    std::vector<std::thread> producers;

    for (int i = 0; i < producer_count; ++i) {
        producers.emplace_back([&queue, i] {
            for (int j = 0; j < tasks_per_producer; ++j) {
                queue.push(i * tasks_per_producer + j);
            }
        });
    }

    for (auto& producer : producers) {
        producer.join();
    }

    int received = 0;

    while (queue.try_pop().has_value()) {
        ++received;
    }

    REQUIRE(received == producer_count * tasks_per_producer);
}