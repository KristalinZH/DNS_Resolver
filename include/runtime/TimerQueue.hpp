#ifndef TIMER_QUEUE_HPP
#define TIMER_QUEUE_HPP

#include "EventLoop.hpp"
#include <functional>
#include <cstddef>
#include <cstdint>
#include <chrono>
#include <memory>

namespace runtime {

using TimerId = std::uint64_t;

class TimerQueue {
public:
    using Clock = std::chrono::steady_clock;
    using TimePoint = Clock::time_point;
    using Duration = Clock::duration;
    using Callback = std::function<void()>;

    explicit TimerQueue(EventLoop& _event_loop);

    ~TimerQueue();

    TimerQueue(const TimerQueue&) = delete;
    TimerQueue& operator=(const TimerQueue&) = delete;

    [[nodiscard]]
    TimerId schedule_at(TimePoint _deadline, Callback _callback);

    [[nodiscard]]
    TimerId schedule_after(Duration _delay, Callback _callback);

    [[nodiscard]]
    bool cancel(TimerId _id);

    [[nodiscard]]
    std::size_t size() const noexcept;

private:
    class Impl;
    std::unique_ptr<Impl> impl;
};

}

#endif
