#include "runtime/ThreadPool.hpp"
#include <catch2/catch_test_macros.hpp>
#include <stdexcept>
#include <atomic>
#include <future>
#include <thread>
#include <vector>

TEST_CASE("ThreadPool requires at least one worker", "[runtime][thread-pool]")
{
    REQUIRE_THROWS_AS(
        runtime::ThreadPool(0),
        std::invalid_argument
    );
}

TEST_CASE("ThreadPool creates the requested number of workers", "[runtime][thread-pool]")
{
    runtime::ThreadPool pool(3);

    REQUIRE(pool.thread_count() == 3);
}

TEST_CASE("ThreadPool executes a task and returns its result", "[runtime][thread-pool]")
{
    runtime::ThreadPool pool(2);

    auto result = pool.submit([] {
        return 2 + 3;
    });

    REQUIRE(result.get() == 5);
}

TEST_CASE("ThreadPool executes multiple tasks", "[runtime][thread-pool]")
{
    runtime::ThreadPool pool(3);

    std::vector<std::future<int>> results;

    for (int i = 0; i < 10; ++i) {
        results.push_back(pool.submit([i] {
            return i * 2;
        }));
    }

    for (int i = 0; i < 10; ++i) {
        REQUIRE(results[i].get() == i * 2);
    }
}

TEST_CASE("ThreadPool executes tasks on worker threads", "[runtime][thread-pool]")
{
    runtime::ThreadPool pool(1);

    const auto caller_id = std::this_thread::get_id();

    auto worker_id = pool.submit([] {
        return std::this_thread::get_id();
    });

    REQUIRE(worker_id.get() != caller_id);
}

TEST_CASE("ThreadPool propagates task exceptions through future", "[runtime][thread-pool]")
{
    runtime::ThreadPool pool(1);

    auto result = pool.submit([]() -> int {
        throw std::runtime_error("Task failed");
    });

    REQUIRE_THROWS_AS(
        result.get(),
        std::runtime_error
    );

    auto next_result = pool.submit([] {
        return 42;
    });

    REQUIRE(next_result.get() == 42);
}

TEST_CASE("ThreadPool shutdown completes pending tasks", "[runtime][thread-pool]")
{
    runtime::ThreadPool pool(2);

    std::atomic<int> completed{0};

    std::vector<std::future<void>> results;

    for (int i = 0; i < 20; ++i) {
        results.push_back(pool.submit([&completed] {
            completed.fetch_add(1);
        }));
    }

    pool.shutdown();

    for (auto& result : results) {
        result.get();
    }

    REQUIRE(completed.load() == 20);
}

TEST_CASE("ThreadPool rejects submissions after shutdown", "[runtime][thread-pool]")
{
    runtime::ThreadPool pool(2);

    pool.shutdown();

    REQUIRE_THROWS_AS(
        pool.submit([] {}),
        std::logic_error
    );
}

TEST_CASE("ThreadPool shutdown can be called more than once", "[runtime][thread-pool]")
{
    runtime::ThreadPool pool(2);

    pool.shutdown();

    REQUIRE_NOTHROW(pool.shutdown());
}