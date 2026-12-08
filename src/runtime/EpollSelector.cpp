#include "runtime/EpollSelector.hpp"
#include <system_error>
#include <sys/epoll.h>
#include <stdexcept>
#include <unistd.h>
#include <cerrno>
#include <vector>

namespace runtime {

EpollSelector::EpollSelector(int _max_events) : epoll_fd(-1), max_events(_max_events) {
    if (max_events <= 0) {
        throw std::invalid_argument(
            "Maximum number of epoll events must be positive"
        );
    }

    epoll_fd = ::epoll_create1(EPOLL_CLOEXEC);

    if (epoll_fd == -1) {
        throw std::system_error(
            errno,
            std::generic_category(),
            "Failed to create epoll instance"
        );
    }
}

EpollSelector::~EpollSelector() {
    if (epoll_fd != -1) {
        ::close(epoll_fd);
    }
}

void EpollSelector::add(int fd, bool readable, bool writable) {
    if (fd < 0) {
        throw std::invalid_argument("Invalid file descriptor");
    }

    if (!readable && !writable) {
        throw std::invalid_argument(
            "At least one event interest must be enabled"
        );
    }

    epoll_event event{};
    event.events = 0;
    event.data.fd = fd;

    if (readable) {
        event.events |= EPOLLIN;
    }

    if (writable) {
        event.events |= EPOLLOUT;
    }

    if (::epoll_ctl(epoll_fd, EPOLL_CTL_ADD, fd, &event) == -1) {
        throw std::system_error(
            errno,
            std::generic_category(),
            "Failed to add file descriptor to epoll"
        );
    }
}

void EpollSelector::modify(int fd, bool readable, bool writable) {
    if (fd < 0) {
        throw std::invalid_argument("Invalid file descriptor");
    }

    if (!readable && !writable) {
        throw std::invalid_argument(
            "At least one event interest must be enabled"
        );
    }

    epoll_event event{};
    event.events = 0;
    event.data.fd = fd;

    if (readable) {
        event.events |= EPOLLIN;
    }

    if (writable) {
        event.events |= EPOLLOUT;
    }

    if (::epoll_ctl(epoll_fd, EPOLL_CTL_MOD, fd, &event) == -1) {
        throw std::system_error(
            errno,
            std::generic_category(),
            "Failed to modify epoll registration"
        );
    }
}

void EpollSelector::remove(int fd) {
    if (fd < 0) {
        throw std::invalid_argument("Invalid file descriptor");
    }

    if (::epoll_ctl(epoll_fd, EPOLL_CTL_DEL, fd, nullptr) == -1) {
        throw std::system_error(
            errno,
            std::generic_category(),
            "Failed to remove file descriptor from epoll"
        );
    }
}

std::vector<EpollReadyEvent> EpollSelector::wait(int timeout_ms) const {
    if (timeout_ms < -1) {
        throw std::invalid_argument(
            "Timeout must be -1 or a non-negative value"
        );
    }

    std::vector<epoll_event> events(
        static_cast<std::size_t>(max_events)
    );

    int ready_count;

    do {
        ready_count = ::epoll_wait(
            epoll_fd,
            events.data(),
            max_events,
            timeout_ms
        );
    } while (ready_count == -1 && errno == EINTR);

    if (ready_count == -1) {
        throw std::system_error(
            errno,
            std::generic_category(),
            "epoll_wait failed"
        );
    }

    std::vector<EpollReadyEvent> result;
    result.reserve(static_cast<std::size_t>(ready_count));

    for (int i = 0; i < ready_count; ++i) {
        const std::uint32_t flags = events[i].events;

        result.push_back({
            .fd = events[i].data.fd,
            .readable = (flags & EPOLLIN) != 0,
            .writable = (flags & EPOLLOUT) != 0,
            .error = (flags & EPOLLERR) != 0,
            .hangup = (flags & EPOLLHUP) != 0
        });
    }

    return result;
}

}