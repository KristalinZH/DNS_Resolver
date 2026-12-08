#ifndef REACTOR_HPP
#define REACTOR_HPP

#include "network/UDPSocket.hpp"
#include "EpollSelector.hpp"
#include <functional>
#include <optional>
#include <cstddef>
#include <cstdint>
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
    Reactor(const std::string& _address, std::uint16_t _port, DatagramHandler _handler);

    Reactor(const Reactor&) = delete;
    Reactor& operator=(const Reactor&) = delete;

    // Processes events for at most one epoll_wait cycle.
    // Returns the number of datagrams processed.
    [[nodiscard]]
    std::size_t run_once(int timeout_ms = -1);

    // Runs the event loop until stop() is called.
    void run();

    void stop() noexcept;

    [[nodiscard]]
    network::UDPEndpoint local_endpoint() const;

private:
    network::UDPSocket socket;
    EpollSelector selector;
    DatagramHandler handler;
    bool running{false};

    [[nodiscard]]
    std::size_t handle_readable_event();
};

} 

#endif