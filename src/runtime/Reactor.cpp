#include "runtime/Reactor.hpp"
#include <stdexcept>
#include <utility>

namespace runtime {

Reactor::Reactor(const std::string& _address, std::uint16_t _port, DatagramHandler _handler, std::size_t _worker_count)
    : socket(),
      selector(),
      handler(std::move(_handler)),
      completion_event(),
      completions(),
      thread_pool(_worker_count)
{
    if (!handler) {
        throw std::invalid_argument(
            "Reactor requires a valid datagram handler"
        );
    }

    socket.bind(_address, _port);

    selector.add(socket.native_handle(), true, false);
    selector.add(completion_event.native_handle(), true, false);
}

std::size_t Reactor::run_once(int timeout_ms) {
    const auto events = selector.wait(timeout_ms);
    std::size_t processed = 0;

    for (const auto& event : events) {
        if (event.error || event.hangup) {
            throw std::runtime_error(
                "A monitored file descriptor reported an epoll error or hangup"
            );
        }

        if (event.fd == socket.native_handle() && event.readable) {
            processed += handle_readable_event();
        }
        else if (event.fd == completion_event.native_handle() && event.readable) {
            handle_completion_event();
        }
    }

    return processed;
}

std::size_t Reactor::handle_readable_event() {
    std::size_t processed = 0;

    while (true) {
        network::UDPEndpoint sender{};
        auto packet = socket.receive(sender);

        if (!packet.has_value()) {
            break;
        }

        ++processed;

        // Move packet into the task so that its lifetime is independent
        // of this function.
        (void)thread_pool.submit(
            [this,
             packet = std::move(*packet),
             sender = std::move(sender)]() mutable
            {
                try {
                    const auto response = handler(
                        std::span<const std::uint8_t>(packet),
                        sender
                    );

                    if (!response.has_value()) {
                        return;
                    }

                    post_completion({
                        sender,
                        *response
                    });
                }
                catch (...) {
                    // An exception from one request must not terminate
                    // the worker thread or the entire server.
                    // The request is dropped for now.
                }
            }
        );
    }

    return processed;
}

void Reactor::post_completion(DatagramCompletion completion) {
    completions.push(std::move(completion));
    completion_event.notify();
}

void Reactor::handle_completion_event() {
    (void)completion_event.drain();
    send_completions();
}

void Reactor::send_completions() {
    while (true) {
        auto completion = completions.try_pop();

        if (!completion.has_value()) {
            break;
        }

        const bool sent = socket.send(
            completion->payload,
            completion->destination
        );

        if (!sent) {
            throw std::runtime_error(
                "Could not send completed UDP response immediately"
            );
        }
    }
}

void Reactor::run() {
    running.store(true);

    while (running.load()) {
        (void)run_once(-1);
    }

    // Stop accepting new work and wait for submitted tasks to finish.
    thread_pool.shutdown();

    // Workers may have published completions while shutdown was running.
    // Send those responses before leaving the Reactor thread.
    send_completions();
}

void Reactor::stop() noexcept {
    running.store(false);

    try {
        completion_event.notify();
    }
    catch (...) {
        // stop() is noexcept.
    }
}

network::UDPEndpoint Reactor::local_endpoint() const {
    return socket.local_endpoint();
}

}