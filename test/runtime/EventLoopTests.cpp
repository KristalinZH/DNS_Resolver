#include "runtime/EventLoop.hpp"
#include <catch2/catch_test_macros.hpp>
#include <condition_variable>
#include <stdexcept>
#include <unistd.h>
#include <atomic>
#include <chrono>
#include <future>
#include <thread>
#include <mutex>

namespace {

using namespace std::chrono_literals;

struct Pipe {
    int read_fd{-1};
    int write_fd{-1};

    Pipe()
    {
        int descriptors[2];

        if (::pipe(descriptors) == -1) {
            throw std::runtime_error("Could not create pipe");
        }

        read_fd = descriptors[0];
        write_fd = descriptors[1];
    }

    ~Pipe()
    {
        if (read_fd != -1) {
            ::close(read_fd);
        }

        if (write_fd != -1) {
            ::close(write_fd);
        }
    }

    Pipe(const Pipe&) = delete;
    Pipe& operator=(const Pipe&) = delete;
};

}

TEST_CASE("EventLoop can be constructed and destroyed", "[runtime][event_loop]")
{
    REQUIRE_NOTHROW(runtime::EventLoop{});
}

TEST_CASE("EventLoop rejects invalid maximum event count", "[runtime][event_loop]")
{
    REQUIRE_THROWS_AS(
        runtime::EventLoop{0},
        std::invalid_argument
    );
}

TEST_CASE("EventLoop executes a posted task", "[runtime][event_loop]")
{
    runtime::EventLoop event_loop;

    std::promise<void> task_executed;
    auto future = task_executed.get_future();

    std::thread loop_thread([&event_loop] {
        event_loop.run();
    });

    while (!event_loop.running()) {
        std::this_thread::yield();
    }

    event_loop.post([&task_executed] {
        task_executed.set_value();
    });

    const auto result = future.wait_for(1s);

    event_loop.stop();
    loop_thread.join();

    REQUIRE(result == std::future_status::ready);
    REQUIRE_FALSE(event_loop.running());
}

TEST_CASE("EventLoop executes a task posted from another thread", "[runtime][event_loop]")
{
    runtime::EventLoop event_loop;

    std::promise<void> task_executed;
    auto future = task_executed.get_future();

    std::thread loop_thread([&event_loop] {
        event_loop.run();
    });

    while (!event_loop.running()) {
        std::this_thread::yield();
    }

    std::thread producer([&event_loop, &task_executed] {
        event_loop.post([&task_executed] {
            task_executed.set_value();
        });
    });

    producer.join();

    const auto result = future.wait_for(1s);

    event_loop.stop();
    loop_thread.join();

    REQUIRE(result == std::future_status::ready);
}

TEST_CASE("EventLoop handles a readable file descriptor", "[runtime][event_loop]")
{
    runtime::EventLoop event_loop;
    Pipe pipe;

    std::promise<void> event_received;
    auto future = event_received.get_future();

    event_loop.register_io(
        pipe.read_fd,
        runtime::IOInterest::read,
        [&event_received](const runtime::IOEvent& event) {
            if (!event.readable) {
                return;
            }

            char buffer;
            (void)::read(event.fd, &buffer, sizeof(buffer));

            event_received.set_value();
        }
    );

    std::thread loop_thread([&event_loop] {
        event_loop.run();
    });

    while (!event_loop.running()) {
        std::this_thread::yield();
    }

    const char message = 'A';
    REQUIRE(::write(pipe.write_fd, &message, sizeof(message)) == 1);

    const auto result = future.wait_for(1s);

    event_loop.stop();
    loop_thread.join();

    REQUIRE(result == std::future_status::ready);
}

TEST_CASE("EventLoop can modify an I/O registration", "[runtime][event_loop]")
{
    runtime::EventLoop event_loop;
    Pipe pipe;

    std::promise<void> event_received;
    auto future = event_received.get_future();

    event_loop.register_io(
        pipe.write_fd,
        runtime::IOInterest::read,
        [&event_loop, &event_received](const runtime::IOEvent& event) {
            if (!event.writable) {
                return;
            }

            event_loop.unregister_io(event.fd);
            event_received.set_value();
        }
    );

    event_loop.modify_io(
        pipe.write_fd,
        runtime::IOInterest::write
    );

    std::thread loop_thread([&event_loop] {
        event_loop.run();
    });

    while (!event_loop.running()) {
        std::this_thread::yield();
    }

    const auto result = future.wait_for(1s);

    event_loop.stop();
    loop_thread.join();

    REQUIRE(result == std::future_status::ready);
}

TEST_CASE("EventLoop can unregister an I/O registration", "[runtime][event_loop]")
{
    runtime::EventLoop event_loop;
    Pipe pipe;

    event_loop.register_io(
        pipe.read_fd,
        runtime::IOInterest::read,
        [](const runtime::IOEvent&) {}
    );

    REQUIRE_NOTHROW(
        event_loop.unregister_io(pipe.read_fd)
    );

    REQUIRE_THROWS_AS(
        event_loop.unregister_io(pipe.read_fd),
        std::logic_error
    );
}

TEST_CASE("EventLoop rejects duplicate registrations", "[runtime][event_loop]")
{
    runtime::EventLoop event_loop;
    Pipe pipe;

    event_loop.register_io(
        pipe.read_fd,
        runtime::IOInterest::read,
        [](const runtime::IOEvent&) {}
    );

    REQUIRE_THROWS_AS(
        event_loop.register_io(
            pipe.read_fd,
            runtime::IOInterest::read,
            [](const runtime::IOEvent&) {}
        ),
        std::logic_error
    );
}

TEST_CASE("EventLoop rejects invalid I/O handlers", "[runtime][event_loop]")
{
    runtime::EventLoop event_loop;
    Pipe pipe;

    REQUIRE_THROWS_AS(
        event_loop.register_io(
            pipe.read_fd,
            runtime::IOInterest::read,
            {}
        ),
        std::invalid_argument
    );
}

TEST_CASE("EventLoop rejects operations on unregistered descriptors", "[runtime][event_loop]")
{
    runtime::EventLoop event_loop;
    Pipe pipe;

    REQUIRE_THROWS_AS(
        event_loop.modify_io(
            pipe.read_fd,
            runtime::IOInterest::write
        ),
        std::logic_error
    );

    REQUIRE_THROWS_AS(
        event_loop.unregister_io(pipe.read_fd),
        std::logic_error
    );
}

TEST_CASE("EventLoop stop wakes a blocked event loop", "[runtime][event_loop]")
{
    runtime::EventLoop event_loop;

    std::thread loop_thread([&event_loop] {
        event_loop.run();
    });

    while (!event_loop.running()) {
        std::this_thread::yield();
    }

    event_loop.stop();
    loop_thread.join();

    REQUIRE_FALSE(event_loop.running());
}

TEST_CASE("EventLoop rejects empty tasks", "[runtime][event_loop]")
{
    runtime::EventLoop event_loop;

    REQUIRE_THROWS_AS(
        event_loop.post({}),
        std::invalid_argument
    );
}
