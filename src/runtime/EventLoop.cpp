#include "runtime/EventFD.hpp"
#include "runtime/EventLoop.hpp"
#include "runtime/EpollSelector.hpp"
#include <unordered_map>
#include <stdexcept>
#include <utility>
#include <atomic>
#include <thread>
#include <deque>
#include <mutex>

namespace runtime {

namespace {

std::pair<bool, bool> to_epoll_interest(IOInterest _interest)
{
    switch (_interest) {
        case IOInterest::read:
            return {true, false};

        case IOInterest::write:
            return {false, true};

        case IOInterest::read_write:
            return {true, true};
    }

    throw std::invalid_argument("Invalid I/O interest");
}

}

class EventLoop::Impl {
public:
    explicit Impl(int _max_events) : selector(_max_events), wakeup_event() {
        selector.add(wakeup_event.native_handle(), true, false);
    }

    struct Registration {
        IOHandler handler;
    };

    EpollSelector selector;
    EventFD wakeup_event;

    std::unordered_map<int, Registration> registrations;

    std::mutex tasks_mutex;
    std::deque<Task> tasks;

    std::atomic<bool> is_running{false};
    std::atomic<bool> stop_requested{false};

    std::thread::id loop_thread_id{};

    void execute_pending_tasks()
    {
        std::deque<Task> pending_tasks;

        {
            std::lock_guard<std::mutex> lock(tasks_mutex);
            pending_tasks.swap(tasks);
        }

        for (auto& task : pending_tasks) {
            task();
        }
    }

    void process_io_event(const EpollReadyEvent& _event)
    {
        const auto iterator = registrations.find(_event.fd);

        if (iterator == registrations.end()) {
            return;
        }

        const IOHandler handler = iterator->second.handler;

        const IOEvent event{
            _event.fd,
            _event.readable,
            _event.writable,
            _event.error,
            _event.hangup
        };

        handler(event);
    }
};

EventLoop::EventLoop(int _max_events) : impl(std::make_unique<Impl>(_max_events)) {
}

EventLoop::~EventLoop() {
    stop();
}

void EventLoop::register_io(int _fd, IOInterest _interest, IOHandler _handler) {
    if (!_handler) {
        throw std::invalid_argument(
            "EventLoop requires a valid I/O handler"
        );
    }

    if (impl->is_running.load() && std::this_thread::get_id() != impl->loop_thread_id) {
        throw std::logic_error(
            "I/O registrations must be modified from the EventLoop thread"
        );
    }

    if (impl->registrations.contains(_fd)) {
        throw std::logic_error(
            "File descriptor is already registered"
        );
    }

    const auto [readable, writable] = to_epoll_interest(_interest);

    impl->selector.add(_fd, readable, writable);

    try {
        impl->registrations.emplace(
            _fd,
            Impl::Registration{std::move(_handler)}
        );
    }
    catch (...) {
        impl->selector.remove(_fd);
        throw;
    }
}

void EventLoop::modify_io(int _fd, IOInterest _interest) {
    if (impl->is_running.load() && std::this_thread::get_id() != impl->loop_thread_id) {
        throw std::logic_error(
            "I/O registrations must be modified from the EventLoop thread"
        );
    }

    if (!impl->registrations.contains(_fd)) {
        throw std::logic_error(
            "File descriptor is not registered"
        );
    }

    const auto [readable, writable] = to_epoll_interest(_interest);

    impl->selector.modify(_fd, readable, writable);
}

void EventLoop::unregister_io(int _fd) {
    if (impl->is_running.load() && std::this_thread::get_id() != impl->loop_thread_id) {
        throw std::logic_error(
            "I/O registrations must be modified from the EventLoop thread"
        );
    }

    if (!impl->registrations.contains(_fd)) {
        throw std::logic_error(
            "File descriptor is not registered"
        );
    }

    impl->selector.remove(_fd);
    impl->registrations.erase(_fd);
}

void EventLoop::post(Task _task) {
    if (!_task) {
        throw std::invalid_argument("Cannot post an empty task");
    }

    {
        std::lock_guard<std::mutex> lock(impl->tasks_mutex);

        if (impl->stop_requested.load()) {
            throw std::logic_error("Cannot post a task to a stopped EventLoop");
        }

        impl->tasks.push_back(std::move(_task));
    }

    impl->wakeup_event.notify();
}

void EventLoop::run() {
    bool expected = false;

    if (!impl->is_running.compare_exchange_strong(expected, true)) {
        throw std::logic_error(
            "EventLoop is already running"
        );
    }

    struct RunningGuard {
        Impl& implementation;

        ~RunningGuard()
        {
            implementation.loop_thread_id = {};
            implementation.is_running.store(false);
        }
    } guard{*impl};

    impl->loop_thread_id = std::this_thread::get_id();

    while (!impl->stop_requested.load()) {
        const auto events = impl->selector.wait(-1);

        for (const auto& event : events) {
            if (event.fd == impl->wakeup_event.native_handle()) {
                (void)impl->wakeup_event.drain();
                impl->execute_pending_tasks();
                continue;
            }

            impl->process_io_event(event);
        }
    }

    // Process tasks that were already queued before shutdown.
    impl->execute_pending_tasks();
}

void EventLoop::stop() noexcept {
    try {
        {
            std::lock_guard<std::mutex> lock(impl->tasks_mutex);
            impl->stop_requested.store(true);
        }

        impl->wakeup_event.notify();
    }
    catch (...) {
        // stop() must not throw.
    }
}

bool EventLoop::running() const noexcept {
    return impl->is_running.load();
}

}
