#ifndef EPOLL_SELECTOR_HPP
#define EPOLL_SELECTOR_HPP

#include <cstdint>
#include <vector>

namespace runtime {

struct EpollReadyEvent {
    int fd;
    bool readable;
    bool writable;
    bool error;
    bool hangup;
};

class EpollSelector {
public:
    explicit EpollSelector(int _max_events = 64);
    ~EpollSelector();

    EpollSelector(const EpollSelector&) = delete;
    EpollSelector& operator=(const EpollSelector&) = delete;

    void add(int fd, bool readable = true, bool writable = false);
    void modify(int fd, bool readable = true, bool writable = false);
    void remove(int fd);

    [[nodiscard]]
    std::vector<EpollReadyEvent> wait(int timeout_ms = -1) const;

private:
    int epoll_fd;
    int max_events;
};

}

#endif