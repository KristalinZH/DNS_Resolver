#include "runtime/TimerQueue.hpp"
#include "runtime/EventLoop.hpp"
#include <sys/timerfd.h>
#include <unordered_map>
#include <system_error>
#include <algorithm>
#include <stdexcept>
#include <unistd.h>
#include <utility>
#include <cstring>
#include <memory>
#include <cerrno>
#include <vector>
#include <ctime>
#include <mutex>
#include <queue>

namespace runtime {

class TimerQueue::Impl {
public:
    struct Timer {
        TimerId id;
        TimePoint deadline;
        Callback callback;
    };

    struct TimerCompare {
        bool operator()(const std::shared_ptr<Timer>& _left, const std::shared_ptr<Timer>& _right) const noexcept {
            return _left->deadline > _right->deadline;
        }
    };

    explicit Impl(EventLoop& _event_loop) : event_loop(_event_loop) {

        timer_fd = timerfd_create(
            CLOCK_MONOTONIC,
            TFD_NONBLOCK | TFD_CLOEXEC
        );

        if (timer_fd == -1) {
            throw std::system_error(
                errno,
                std::system_category(),
                "Failed to create timerfd"
            );
        }

        try {
            event_loop.register_io(
                timer_fd,
                IOInterest::read,
                [this](const IOEvent& _event) {
                    handle_timer_event(_event);
                }
            );
        } catch (...) {
            ::close(timer_fd);
            timer_fd = -1;
            throw;
        }
    }

    ~Impl() {
        if (timer_fd != -1) {
            try {
                event_loop.unregister_io(timer_fd);
            } catch (...) {
                // The EventLoop must outlive TimerQueue.
                // Destruction must happen when unregistering is allowed.
            }

            ::close(timer_fd);
        }
    }

    TimerId schedule_at(TimePoint _deadline, Callback _callback) {
        if (!_callback) {
            throw std::invalid_argument(
                "Timer callback must not be empty"
            );
        }

        std::lock_guard<std::mutex> lock(mutex);

        if (next_id == 0) {
            throw std::overflow_error("Timer ID space exhausted");
        }

        const TimerId id = next_id++;

        auto timer = std::make_shared<Timer>(
            Timer{id, _deadline, std::move(_callback)}
        );

        active_timers.emplace(id, timer);

        try {
            timers.push(timer);
            rearm_locked();
        } catch (...) {
            active_timers.erase(id);
            throw;
        }

        return id;
    }

    TimerId schedule_after(Duration _delay, Callback _callback) {
        return schedule_at(Clock::now() + _delay, std::move(_callback));
    }

    bool cancel(TimerId _id) {
        std::lock_guard<std::mutex> lock(mutex);

        const auto iterator = active_timers.find(_id);

        if (iterator == active_timers.end()) {
            return false;
        }

        active_timers.erase(iterator);
        rearm_locked();

        return true;
    }

    std::size_t size() const noexcept {
        std::lock_guard<std::mutex> lock(mutex);
        return active_timers.size();
    }

private:
    EventLoop& event_loop;
    int timer_fd{-1};

    mutable std::mutex mutex;

    TimerId next_id{1};

    std::priority_queue<
        std::shared_ptr<Timer>,
        std::vector<std::shared_ptr<Timer>>,
        TimerCompare
    > timers;

    std::unordered_map<TimerId, std::shared_ptr<Timer>> active_timers;

    void discard_inactive_timers_locked() {
        while (!timers.empty()) {
            const auto& timer = timers.top();

            const auto iterator = active_timers.find(timer->id);

            if (
                iterator != active_timers.end() &&
                iterator->second == timer
            ) {
                break;
            }

            timers.pop();
        }
    }

    void rearm_locked() {
        discard_inactive_timers_locked();

        itimerspec specification{};

        if (!timers.empty()) {
            const auto now = Clock::now();
            auto remaining = timers.top()->deadline - now;

            if (remaining <= Duration::zero()) {
                remaining = std::chrono::nanoseconds(1);
            }

            const auto seconds =
                std::chrono::duration_cast<std::chrono::seconds>(
                    remaining
                );

            const auto nanoseconds =
                std::chrono::duration_cast<std::chrono::nanoseconds>(
                    remaining - seconds
                );

            specification.it_value.tv_sec =
                static_cast<time_t>(seconds.count());

            specification.it_value.tv_nsec =
                static_cast<long>(nanoseconds.count());
        }

        if (timerfd_settime(
                timer_fd,
                0,
                &specification,
                nullptr
            ) == -1) {
            throw std::system_error(
                errno,
                std::system_category(),
                "Failed to configure timerfd"
            );
        }
    }

    void handle_timer_event(const IOEvent& _event) {
        if (_event.error || _event.hangup) {
            throw std::runtime_error("TimerFD reported an I/O error");
        }

        drain_timer_fd();

        std::vector<Callback> callbacks;

        {
            std::lock_guard<std::mutex> lock(mutex);

            const auto now = Clock::now();

            discard_inactive_timers_locked();

            while (
                !timers.empty() &&
                timers.top()->deadline <= now
            ) {
                auto timer = timers.top();
                timers.pop();

                const auto iterator =
                    active_timers.find(timer->id);

                if (
                    iterator == active_timers.end() ||
                    iterator->second != timer
                ) {
                    continue;
                }

                callbacks.push_back(std::move(timer->callback));
                active_timers.erase(iterator);

                discard_inactive_timers_locked();
            }

            rearm_locked();
        }

        // Never execute user callbacks while holding the mutex.
        for (auto& callback : callbacks) {
            callback();
        }
    }

    void drain_timer_fd() {
        std::uint64_t expirations{0};

        while (true) {
            const auto result = ::read(
                timer_fd,
                &expirations,
                sizeof(expirations)
            );

            if (result == sizeof(expirations)) {
                continue;
            }

            if (result == -1 && errno == EINTR) {
                continue;
            }

            if (result == -1 && errno == EAGAIN) {
                return;
            }

            if (result == -1) {
                throw std::system_error(
                    errno,
                    std::system_category(),
                    "Failed to read timerfd"
                );
            }

            throw std::runtime_error("Unexpected timerfd read result");
        }
    }
};

TimerQueue::TimerQueue(EventLoop& _event_loop) : impl(std::make_unique<Impl>(_event_loop)) {}

TimerQueue::~TimerQueue() = default;

TimerId TimerQueue::schedule_at(TimePoint _deadline, Callback _callback) {
    return impl->schedule_at(_deadline, std::move(_callback));
}

TimerId TimerQueue::schedule_after(Duration _delay, Callback _callback) {
    return impl->schedule_after(_delay, std::move(_callback));
}

bool TimerQueue::cancel(TimerId _id) {
    return impl->cancel(_id);
}

std::size_t TimerQueue::size() const noexcept {
    return impl->size();
}

}
