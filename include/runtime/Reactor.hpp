#ifndef REACTOR_HPP
#define REACTOR_HPP

#include "runtime/EventFD.hpp"
#include "network/UDPSocket.hpp"
#include "runtime/ThreadPool.hpp"
#include "runtime/EpollSelector.hpp"
#include "runtime/CompletionQueue.hpp"
#include <functional>
#include <optional>
#include <cstddef>
#include <cstdint>
#include <atomic>
#include <string>
#include <vector>
#include <span>

namespace runtime {

using DatagramHandler = std::function<
    std::optional<std::vector<std::uint8_t>>(
        std::span<const std::uint8_t>,
        const network::UDPEndpoint&
    )
>;

class Reactor {
public:
    Reactor(const std::string& _address, std::uint16_t _port, DatagramHandler _handler, std::size_t _worker_count = 4);

    Reactor(const Reactor&) = delete;
    Reactor& operator=(const Reactor&) = delete;

    [[nodiscard]]
    std::size_t run_once(int timeout_ms = -1);

    void run();
    void stop() noexcept;

    [[nodiscard]]
    network::UDPEndpoint local_endpoint() const;

    void post_completion(DatagramCompletion completion);

private:
    network::UDPSocket socket;
    EpollSelector selector;
    DatagramHandler handler;

    EventFD completion_event;
    CompletionQueue completions;
    ThreadPool thread_pool;

    std::atomic<bool> running{false};

    [[nodiscard]]
    std::size_t handle_readable_event();

    void handle_completion_event();
    void send_completions();
};

}

#endif
