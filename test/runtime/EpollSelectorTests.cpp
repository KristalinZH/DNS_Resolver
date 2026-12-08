#include "runtime/EpollSelector.hpp"
#include <catch2/catch_test_macros.hpp>
#include <system_error>
#include <unistd.h>
#include <cstdint>
#include <array>

namespace {

class PipeGuard {
public:
    PipeGuard()
    {
        if (::pipe(fds_.data()) == -1) {
            throw std::system_error(
                errno,
                std::generic_category(),
                "Failed to create test pipe"
            );
        }
    }

    ~PipeGuard()
    {
        ::close(fds_[0]);
        ::close(fds_[1]);
    }

    int read_fd() const { return fds_[0]; }
    int write_fd() const { return fds_[1]; }

private:
    std::array<int, 2> fds_{};
};

}

TEST_CASE("EpollSelector rejects invalid event capacity", "[runtime][epoll]")
{
    REQUIRE_THROWS_AS(
        runtime::EpollSelector(0),
        std::invalid_argument
    );

    REQUIRE_THROWS_AS(
        runtime::EpollSelector(-1),
        std::invalid_argument
    );
}

TEST_CASE("EpollSelector detects readable file descriptors", "[runtime][epoll]")
{
    PipeGuard pipe;
    runtime::EpollSelector selector;

    selector.add(pipe.read_fd());

    const std::uint8_t message = 42;

    REQUIRE(::write(
        pipe.write_fd(),
        &message,
        sizeof(message)
    ) == sizeof(message));

    const auto events = selector.wait(1000);

    REQUIRE(events.size() == 1);
    REQUIRE(events[0].fd == pipe.read_fd());
    REQUIRE(events[0].readable);
    REQUIRE_FALSE(events[0].error);
    REQUIRE_FALSE(events[0].hangup);

    std::uint8_t received{};

    REQUIRE(::read(
        pipe.read_fd(),
        &received,
        sizeof(received)
    ) == sizeof(received));

    REQUIRE(received == message);

    REQUIRE(selector.wait(0).empty());
}

TEST_CASE("EpollSelector can modify registered events", "[runtime][epoll]")
{
    PipeGuard pipe;
    runtime::EpollSelector selector;

    selector.add(pipe.read_fd(), true, false);

    const std::uint8_t message = 7;

    REQUIRE(::write(
        pipe.write_fd(),
        &message,
        sizeof(message)
    ) == sizeof(message));

    auto events = selector.wait(1000);

    REQUIRE(events.size() == 1);
    REQUIRE(events[0].readable);

    selector.modify(pipe.read_fd(), false, true);

    events = selector.wait(0);

    REQUIRE(events.empty());
}

TEST_CASE("EpollSelector can remove registered file descriptors", "[runtime][epoll]")
{
    PipeGuard pipe;
    runtime::EpollSelector selector;

    selector.add(pipe.read_fd());

    const std::uint8_t message = 1;

    REQUIRE(::write(
        pipe.write_fd(),
        &message,
        sizeof(message)
    ) == sizeof(message));

    selector.remove(pipe.read_fd());

    REQUIRE(selector.wait(0).empty());
}

TEST_CASE("EpollSelector rejects duplicate registrations", "[runtime][epoll]")
{
    PipeGuard pipe;
    runtime::EpollSelector selector;

    selector.add(pipe.read_fd());

    REQUIRE_THROWS_AS(
        selector.add(pipe.read_fd()),
        std::system_error
    );
}

TEST_CASE("EpollSelector rejects registrations without event interests", "[runtime][epoll]")
{
    PipeGuard pipe;
    runtime::EpollSelector selector;

    REQUIRE_THROWS_AS(
        selector.add(pipe.read_fd(), false, false),
        std::invalid_argument
    );

    REQUIRE_THROWS_AS(
        selector.modify(pipe.read_fd(), false, false),
        std::invalid_argument
    );
}

TEST_CASE("EpollSelector rejects invalid timeout", "[runtime][epoll]")
{
    runtime::EpollSelector selector;

    REQUIRE_THROWS_AS(
        selector.wait(-2),
        std::invalid_argument
    );
}