#include "runtime/Reactor.hpp"
#include <system_error>
#include <stdexcept>
#include <utility>

namespace runtime {

Reactor::Reactor(const std::string& _address, std::uint16_t _port, DatagramHandler _handler)
    : socket(),
      selector(),
      handler(std::move(_handler))
{
    if (!handler) {
        throw std::invalid_argument(
            "Reactor requires a valid datagram handler"
        );
    }

    socket.bind(_address, _port);

    selector.add(
        socket.native_handle(),
        true,
        false
    );
}

// std::size_t Reactor::run_once(int timeout_ms)
// {
//     const auto events = selector.wait(timeout_ms);

//     std::size_t processed = 0;

//     for (const auto& event : events) {
//         if (event.error || event.hangup) {
//             throw std::runtime_error(
//                 "UDP socket reported an epoll error or hangup"
//             );
//         }

//         if (event.fd == socket.native_handle() &&
//             event.readable) {
//             handle_readable_event();

//             // handle_readable_event drains all available datagrams.
//             // Count is maintained separately in that function in a
//             // future refinement; for now, run_once reports readiness.
//             ++processed;
//         }
//     }

//     return processed;
// }

std::size_t Reactor::run_once(int timeout_ms)
{
    const auto events = selector.wait(timeout_ms);

    std::size_t processed = 0;

    for (const auto& event : events) {
        if (event.error || event.hangup) {
            throw std::runtime_error(
                "UDP socket reported an epoll error or hangup"
            );
        }

        if (event.fd == socket.native_handle() && event.readable) {
            processed += handle_readable_event();
        }
    }

    return processed;
}

// void Reactor::handle_readable_event()
// {
//     while (true) {
//         network::UDPEndpoint sender{};

//         auto packet = socket.receive(sender);

//         if (!packet.has_value()) {
//             break;
//         }

//         const auto response = handler(
//             std::span<const std::uint8_t>(*packet),
//             sender
//         );

//         if (!response.has_value()) {
//             continue;
//         }

//         const bool sent = socket.send(
//             *response,
//             sender
//         );

//         if (!sent) {
//             throw std::runtime_error(
//                 "Could not send UDP response immediately"
//             );
//         }
//     }
// }

std::size_t Reactor::handle_readable_event()
{
    std::size_t processed = 0;

    while (true) {
        network::UDPEndpoint sender{};

        auto packet = socket.receive(sender);

        if (!packet.has_value()) {
            break;
        }

        ++processed;

        const auto response = handler(std::span<const std::uint8_t>(*packet), sender);

        if (!response.has_value()) {
            continue;
        }

        const bool sent = socket.send(*response, sender);

        if (!sent) {
            throw std::runtime_error(
                "Could not send UDP response immediately"
            );
        }
    }

    return processed;
}

void Reactor::run()
{
    running = true;

    while (running) {
        (void)run_once(-1);
    }
}

void Reactor::stop() noexcept
{
    running = false;
}

network::UDPEndpoint Reactor::local_endpoint() const
{
    return socket.local_endpoint();
}

}