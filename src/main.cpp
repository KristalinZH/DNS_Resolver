#include "runtime/Reactor.hpp"
#include "runtime/EventLoop.hpp"
#include "runtime/TimerQueue.hpp"
#include "dns_codec/DNSMessageCodec.hpp"
#include "resolver/DNSRequestHandler.hpp"
#include "resolver/forwarding/ForwardingResolver.hpp"
#include "transport/UDPUpstreamTransport.hpp"
#include <string_view>
#include <system_error>
#include <exception>
#include <iostream>
#include <charconv>
#include <optional>
#include <utility>
#include <cstdint>
#include <string>
#include <vector>

namespace {

bool parse_port(const char* _value, std::uint16_t& _port) {
    const std::string_view text(_value);

    unsigned int parsed_port = 0;

    const auto [end, error] = std::from_chars(
        text.data(),
        text.data() + text.size(),
        parsed_port
    );

    if (error != std::errc{} ||
        end != text.data() + text.size() ||
        parsed_port == 0 ||
        parsed_port > 65535) {
        return false;
    }

    _port = static_cast<std::uint16_t>(parsed_port);
    return true;
}

}

int main(int argc, char* argv[]) {
    if (argc > 5) {
        std::cerr
            << "Usage: dns_server "
            << "[listen_address] [listen_port] "
            << "[upstream_address] [upstream_port]\n";

        return 1;
    }

    const std::string listen_address =
        argc >= 2 ? argv[1] : "127.0.0.1";

    std::uint16_t listen_port = 5353;

    if (argc >= 3 && !parse_port(argv[2], listen_port)) {
        std::cerr << "Invalid listening port.\n";
        return 1;
    }

    const std::string upstream_address =
        argc >= 4 ? argv[3] : "8.8.8.8";

    std::uint16_t upstream_port = 53;

    if (argc >= 5 && !parse_port(argv[4], upstream_port)) {
        std::cerr << "Invalid upstream port.\n";
        return 1;
    }

    try {
        // 1. Shared event loop.
        runtime::EventLoop event_loop;

        // 2. Timer queue using the same event loop.
        runtime::TimerQueue timer_queue(event_loop);

        // 3. Concrete UDP transport for upstream DNS requests.
        transport::UDPUpstreamTransport upstream_transport(
            event_loop,
            timer_queue
        );

        // 4. Forwarding resolver.
        resolver::ForwardingResolver forwarding_resolver(
            upstream_transport,
            resolver::DNSUpstreamEndpoint{
                upstream_address,
                upstream_port
            }
        );

        // 5. DNS request handler.
        resolver::DNSRequestHandler dns_handler(
            forwarding_resolver
        );

        // 6. Reactor receives client datagrams and dispatches them.
        runtime::Reactor reactor(
            event_loop,
            listen_address,
            listen_port,

            [&dns_handler](
                std::span<const std::uint8_t> _packet,
                const network::UDPEndpoint&,
                runtime::DatagramCompletionHandler _completion
            ) {
                DNSMessage request;

                try {
                    request = dns_codec::decode_message(_packet);
                }
                catch (const std::exception& error) {
                    std::cerr
                        << "Failed to decode DNS request: "
                        << error.what()
                        << '\n';

                    _completion(std::nullopt);
                    return;
                }

                try {
                    dns_handler.async_handle(
                        std::move(request),

                        // Copy the completion handler so it remains
                        // available if async_handle throws.
                        [_completion](DNSMessage _response) mutable {
                            std::optional<std::vector<std::uint8_t>> encoded;

                            try {
                                encoded = dns_codec::encode_message(_response);
                            }
                            catch (const std::exception& error) {
                                std::cerr
                                    << "Failed to encode DNS response: "
                                    << error.what()
                                    << '\n';
                            }

                            _completion(std::move(encoded));
                        }
                    );
                }
                catch (const std::exception& error) {
                    std::cerr
                        << "Failed to handle DNS request: "
                        << error.what()
                        << '\n';

                    _completion(std::nullopt);
                }
            }
        );

        const auto endpoint = reactor.local_endpoint();

        std::cout
            << "DNS server listening on "
            << endpoint.address
            << ':'
            << endpoint.port
            << " (UDP)\n";

        std::cout
            << "Forwarding DNS requests to "
            << upstream_address
            << ':'
            << upstream_port
            << '\n';

        std::cout << "Press Ctrl+C to stop.\n";

        // 7. Start processing I/O events and timers.
        event_loop.run();
    }
    catch (const std::exception& error) {
        std::cerr
            << "DNS server error: "
            << error.what()
            << '\n';

        return 1;
    }

    return 0;
}
