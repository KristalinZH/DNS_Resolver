#ifndef EVENT_FD_HPP
#define EVENT_FD_HPP

#include <cstdint>

namespace runtime {

class EventFD {
public:
    EventFD();

    ~EventFD();

    EventFD(const EventFD&) = delete;
    EventFD& operator=(const EventFD&) = delete;

    EventFD(EventFD&& _other) noexcept;
    EventFD& operator=(EventFD&& _other) noexcept;

    void notify();

    [[nodiscard]]
    std::uint64_t drain();

    [[nodiscard]]
    int native_handle() const noexcept;

    [[nodiscard]]
    bool is_open() const noexcept;

private:
    int fd;

    void close() noexcept;
};

}

#endif