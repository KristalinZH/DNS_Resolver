#include "runtime/Reactor.hpp"
#include <stdexcept>
#include <iostream>
#include <utility>
#include <memory>
#include <atomic>

namespace runtime {

Reactor::Reactor( EventLoop& _event_loop, const std::string& _address, std::uint16_t _port, DatagramHandler _handler, std::size_t _worker_count)
    : event_loop(_event_loop),
      socket(),
      handler(std::move(_handler)),
      thread_pool(_worker_count)
{
    if (!handler) {
        throw std::invalid_argument(
            "Reactor requires a valid datagram handler"
        );
    }

    socket.bind(_address, _port);

    event_loop.register_io(
        socket.native_handle(),
        IOInterest::read,
        [this](const IOEvent& _event) {
            handle_io_event(_event);
        }
    );
}

Reactor::~Reactor() {
    // Wait until all submitted request handlers have finished.
    thread_pool.shutdown();

    // The EventLoop must already be stopped and its thread joined.
    try {
        event_loop.unregister_io(socket.native_handle());
    }
    catch (...) {
        // Destruction must not throw.
    }
}

void Reactor::handle_io_event(const IOEvent& _event) {
    if (_event.error || _event.hangup) {
        std::cerr << "Reactor: UDP socket reported an I/O error or hangup\n";
        return;
    }

    if (_event.readable) {
        try {
            handle_readable_event();
        }
        catch (const std::exception& _exception) {
            std::cerr << "Reactor: failed to receive UDP datagram: " << _exception.what() << '\n';
        }
        catch (...) {
            std::cerr << "Reactor: unknown error while receiving UDP datagram\n";
        }
    }
}

void Reactor::handle_readable_event() {
    while (true) {
        network::UDPEndpoint sender{};
        auto packet = socket.receive(sender);

        if (!packet.has_value()) {
            break;
        }

        (void)thread_pool.submit(
            [this,
             packet = std::move(*packet),
             sender = std::move(sender)]() mutable
            {
                process_datagram(
                    std::move(packet),
                    std::move(sender)
                );
            }
        );
    }
}

void Reactor::process_datagram(std::vector<std::uint8_t> _packet, network::UDPEndpoint _sender) {
    try {
        auto completed = std::make_shared<std::atomic_bool>(false);

        auto destination = _sender;

        handler(
            std::span<const std::uint8_t>(_packet),
            _sender,
            [this,
             completed,
             destination = std::move(destination)](
                std::optional<std::vector<std::uint8_t>> _response
            ) mutable
            {
                if (completed->exchange(true)) {
                    return;
                }

                if (!_response.has_value()) {
                    return;
                }

                event_loop.post(
                    [this,
                     response = std::move(*_response),
                     destination = std::move(destination)]() mutable
                    {
                        send_response(
                            std::move(response),
                            std::move(destination)
                        );
                    }
                );
            }
        );
    }
    catch (const std::exception& _exception) {
        std::cerr << "Reactor: request processing failed: " << _exception.what() << '\n';
    }
    catch (...) {
        std::cerr << "Reactor: unknown error while processing request\n";
    }
}


void Reactor::send_response(std::vector<std::uint8_t> _response, network::UDPEndpoint _destination) {
    try {
        const bool sent = socket.send(_response, _destination);

        if (!sent) {
            std::cerr << "Reactor: UDP response could not be sent immediately\n";
        }
    }
    catch (const std::exception& _exception) {
        std::cerr << "Reactor: failed to send UDP response: " << _exception.what() << '\n';
    }
}

network::UDPEndpoint Reactor::local_endpoint() const {
    return socket.local_endpoint();
}

}
