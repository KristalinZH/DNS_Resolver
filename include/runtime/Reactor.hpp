#ifndef REACTOR_HPP
#define REACTOR_HPP

#include "network/UDPSocket.hpp"
#include "runtime/EventLoop.hpp"
#include "runtime/ThreadPool.hpp"
#include <functional>
#include <optional>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>
#include <span>

namespace runtime {

using DatagramCompletionHandler = std::function<void(std::optional<std::vector<std::uint8_t>>)>;

using DatagramHandler = std::function<void(std::span<const std::uint8_t>, const network::UDPEndpoint&, DatagramCompletionHandler)>;

class Reactor {
public:
    Reactor( EventLoop& _event_loop, const std::string& _address, std::uint16_t _port, DatagramHandler _handler, std::size_t _worker_count = 4);

    ~Reactor();

    Reactor(const Reactor&) = delete;
    Reactor& operator=(const Reactor&) = delete;

    [[nodiscard]]
    network::UDPEndpoint local_endpoint() const;

private:
    EventLoop& event_loop;
    network::UDPSocket socket;
    DatagramHandler handler;
    ThreadPool thread_pool;

    void handle_io_event(const IOEvent& _event);
    void handle_readable_event();

    void process_datagram(std::vector<std::uint8_t> _packet, network::UDPEndpoint _sender);

    void send_response(std::vector<std::uint8_t> _response, network::UDPEndpoint _destination);
};

}

#endif
