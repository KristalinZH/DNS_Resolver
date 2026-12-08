#include "runtime/EventFD.hpp"
#include <sys/eventfd.h>
#include <system_error>
#include <unistd.h>
#include <utility>
#include <cerrno>

namespace runtime {

EventFD::EventFD() : fd(eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC)) {
    if (fd == -1) {
        throw std::system_error(
            errno,
            std::generic_category(),
            "Failed to create eventfd"
        );
    }
}

EventFD::~EventFD() {
    close();
}

EventFD::EventFD(EventFD&& _other) noexcept : fd(std::exchange(_other.fd, -1)) {}

EventFD& EventFD::operator=(EventFD&& _other) noexcept {
    if (this != &_other) {
        close();
        fd = std::exchange(_other.fd, -1);
    }

    return *this;
}

void EventFD::notify() {
    const std::uint64_t value = 1;

    while (true) {
        const auto bytes_written = write(
            fd,
            &value,
            sizeof(value)
        );

        if (bytes_written == sizeof(value)) {
            return;
        }

        if (bytes_written == -1 && errno == EINTR) {
            continue;
        }

        if (bytes_written == -1 && errno == EAGAIN) {
            return;
        }

        if (bytes_written == -1) {
            throw std::system_error(
                errno,
                std::generic_category(),
                "Failed to notify eventfd"
            );
        }

        throw std::system_error(
            std::make_error_code(std::errc::io_error),
            "Unexpected partial eventfd write"
        );
    }
}

std::uint64_t EventFD::drain() {
    std::uint64_t value = 0;

    while (true) {
        const auto bytes_read = read(
            fd,
            &value,
            sizeof(value)
        );

        if (bytes_read == sizeof(value)) {
            return value;
        }

        if (bytes_read == -1 && errno == EINTR) {
            continue;
        }

        if (bytes_read == -1 && errno == EAGAIN) {
            return 0;
        }

        if (bytes_read == -1) {
            throw std::system_error(
                errno,
                std::generic_category(),
                "Failed to drain eventfd"
            );
        }

        throw std::system_error(
            std::make_error_code(std::errc::io_error),
            "Unexpected partial eventfd read"
        );
    }
}

int EventFD::native_handle() const noexcept
{
    return fd;
}

bool EventFD::is_open() const noexcept
{
    return fd != -1;
}

void EventFD::close() noexcept
{
    if (fd != -1) {
        ::close(fd);
        fd = -1;
    }
}

}