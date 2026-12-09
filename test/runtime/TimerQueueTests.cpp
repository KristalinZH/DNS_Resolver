#include "runtime/EventLoop.hpp"
#include "runtime/TimerQueue.hpp"
#include <catch2/catch_test_macros.hpp>
#include <stdexcept>
#include <atomic>
#include <chrono>
#include <future>
#include <thread>
#include <vector>
#include <mutex>

using namespace std::chrono_literals;

TEST_CASE("TimerQueue can be constructed", "[runtime][timer_queue]") {
    runtime::EventLoop event_loop;
    runtime::TimerQueue timer_queue(event_loop);

    REQUIRE(timer_queue.size() == 0);
}

TEST_CASE("TimerQueue executes a scheduled callback", "[runtime][timer_queue]") {
    runtime::EventLoop event_loop;
    runtime::TimerQueue timer_queue(event_loop);

    std::promise<void> callback_executed;
    auto future = callback_executed.get_future();

    const auto timer_id = timer_queue.schedule_after(
        20ms,
        [&callback_executed] {
            callback_executed.set_value();
        }
    );

    REQUIRE(timer_id != 0);
    REQUIRE(timer_queue.size() == 1);

    std::thread loop_thread([&event_loop] {
        event_loop.run();
    });

    const auto result = future.wait_for(1s);

    event_loop.stop();
    loop_thread.join();

    REQUIRE(result == std::future_status::ready);
    REQUIRE(timer_queue.size() == 0);
}

TEST_CASE("TimerQueue executes a timer with a past deadline", "[runtime][timer_queue]") {
    runtime::EventLoop event_loop;
    runtime::TimerQueue timer_queue(event_loop);

    std::promise<void> callback_executed;
    auto future = callback_executed.get_future();

    static_cast<void>(timer_queue.schedule_at(
        runtime::TimerQueue::Clock::now() - 1s,
        [&callback_executed] {
            callback_executed.set_value();
        }
    ));

    std::thread loop_thread([&event_loop] {
        event_loop.run();
    });

    const auto result = future.wait_for(1s);

    event_loop.stop();
    loop_thread.join();

    REQUIRE(result == std::future_status::ready);
}

TEST_CASE("TimerQueue can cancel a timer", "[runtime][timer_queue]") {
    runtime::EventLoop event_loop;
    runtime::TimerQueue timer_queue(event_loop);

    std::atomic<bool> callback_executed{false};

    const auto timer_id = timer_queue.schedule_after(
        50ms,
        [&callback_executed] {
            callback_executed.store(true);
        }
    );

    REQUIRE(timer_queue.size() == 1);
    REQUIRE(timer_queue.cancel(timer_id));
    REQUIRE(timer_queue.size() == 0);
    REQUIRE_FALSE(timer_queue.cancel(timer_id));

    std::thread loop_thread([&event_loop] {
        event_loop.run();
    });

    std::this_thread::sleep_for(100ms);

    event_loop.stop();
    loop_thread.join();

    REQUIRE_FALSE(callback_executed.load());
}

TEST_CASE("TimerQueue executes timers in deadline order", "[runtime][timer_queue]") {
    runtime::EventLoop event_loop;
    runtime::TimerQueue timer_queue(event_loop);

    std::vector<int> execution_order;
    std::promise<void> all_callbacks_executed;
    auto future = all_callbacks_executed.get_future();

    int callback_count = 0;

    static_cast<void>(timer_queue.schedule_after(60ms, [&] {
        execution_order.push_back(3);

        if (++callback_count == 3) {
            all_callbacks_executed.set_value();
        }
    }));

    static_cast<void>(timer_queue.schedule_after(10ms, [&] {
        execution_order.push_back(1);

        if (++callback_count == 3) {
            all_callbacks_executed.set_value();
        }
    }));

    static_cast<void>(timer_queue.schedule_after(35ms, [&] {
        execution_order.push_back(2);

        if (++callback_count == 3) {
            all_callbacks_executed.set_value();
        }
    }));

    std::thread loop_thread([&event_loop] {
        event_loop.run();
    });

    const auto result = future.wait_for(1s);

    event_loop.stop();
    loop_thread.join();

    REQUIRE(result == std::future_status::ready);
    REQUIRE(execution_order == std::vector<int>{1, 2, 3});
    REQUIRE(timer_queue.size() == 0);
}

TEST_CASE("TimerQueue can reschedule after cancelling the earliest timer", "[runtime][timer_queue]") {
    runtime::EventLoop event_loop;
    runtime::TimerQueue timer_queue(event_loop);

    std::promise<void> callback_executed;
    auto future = callback_executed.get_future();

    const auto first_timer = timer_queue.schedule_after(
        2s,
        [] {}
    );

    static_cast<void>(timer_queue.schedule_after(
        30ms,
        [&callback_executed] {
            callback_executed.set_value();
        }
    ));

    REQUIRE(timer_queue.cancel(first_timer));

    std::thread loop_thread([&event_loop] {
        event_loop.run();
    });

    const auto result = future.wait_for(1s);

    event_loop.stop();
    loop_thread.join();

    REQUIRE(result == std::future_status::ready);
}

TEST_CASE("TimerQueue supports scheduling from another thread", "[runtime][timer_queue]") {
    runtime::EventLoop event_loop;
    runtime::TimerQueue timer_queue(event_loop);

    std::promise<void> callback_executed;
    auto future = callback_executed.get_future();

    std::thread loop_thread([&event_loop] {
        event_loop.run();
    });

    while (!event_loop.running()) {
        std::this_thread::yield();
    }

    static_cast<void>(timer_queue.schedule_after(
        20ms,
        [&callback_executed] {
            callback_executed.set_value();
        }
    ));

    const auto result = future.wait_for(1s);

    event_loop.stop();
    loop_thread.join();

    REQUIRE(result == std::future_status::ready);
}

TEST_CASE("TimerQueue rejects an empty callback", "[runtime][timer_queue]") {
    runtime::EventLoop event_loop;
    runtime::TimerQueue timer_queue(event_loop);

    REQUIRE_THROWS_AS(
        timer_queue.schedule_after(10ms, {}),
        std::invalid_argument
    );
}
