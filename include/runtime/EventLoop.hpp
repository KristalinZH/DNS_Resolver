#ifndef EVENT_LOOP_HPP
#define EVENT_LOOP_HPP

#include <cstdint>
#include <functional>
#include <memory>

namespace runtime {

enum class IOInterest : std::uint8_t {
    read,
    write,
    read_write
};

struct IOEvent {
    int fd;
    bool readable;
    bool writable;
    bool error;
    bool hangup;
};

class EventLoop {
public:
    using IOHandler = std::function<void(const IOEvent&)>;
    using Task = std::function<void()>;

    explicit EventLoop(int _max_events = 64);

    ~EventLoop();

    EventLoop(const EventLoop&) = delete;
    EventLoop& operator=(const EventLoop&) = delete;

    void register_io(int _fd, IOInterest _interest, IOHandler _handler);

    void modify_io(int _fd, IOInterest _interest);

    void unregister_io(int _fd);

    void post(Task _task);

    void run();

    void stop() noexcept;

    [[nodiscard]]
    bool running() const noexcept;

private:
    class Impl;

    std::unique_ptr<Impl> impl;
};

}

#endif
