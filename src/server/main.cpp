#include "cache/DNSCache.hpp"
#include "runtime/Reactor.hpp"
#include "resolver/Resolver.hpp"
#include "runtime/EventLoop.hpp"
#include "runtime/TimerQueue.hpp"
#include "resolver/CachingResolver.hpp"
#include "server/CommandLineParser.hpp"
#include "dns_codec/DNSMessageCodec.hpp"
#include "resolver/DNSRequestHandler.hpp"
#include "resolver/recursive/RootHints.hpp"
#include "transport/UDPUpstreamTransport.hpp"
#include "resolver/recursive/RecursiveResolver.hpp"
#include "resolver/forwarding/ForwardingResolver.hpp"
#include <exception>
#include <iostream>
#include <optional>
#include <utility>
#include <cstdint>
#include <vector>
#include <string>
#include <memory>
#include <span>

int main(int argc, char* argv[])
{
    server::CommandLineParser command_line_parser;
    server::ServerConfig config;

    try {
        config = command_line_parser.parse(argc, argv);
    }
    catch (const server::HelpRequested&) {
        const std::string program_name =
            argc > 0 ? argv[0] : "dns_server";

        std::cout
            << server::CommandLineParser::usage(program_name);

        return 0;
    }
    catch (const std::exception& error) {
        std::cerr
            << "Command-line error: "
            << error.what()
            << "\n\n"
            << server::CommandLineParser::usage(
                argc > 0 ? argv[0] : "dns_server"
            );

        return 1;
    }

    try {
        runtime::EventLoop event_loop;

        runtime::TimerQueue timer_queue(event_loop);

        transport::UDPUpstreamTransport upstream_transport(
            event_loop,
            timer_queue
        );

        std::optional<resolver::RootHints> root_hints;

        std::unique_ptr<resolver::Resolver> selected_resolver;

        if (config.mode == server::ResolverMode::forwarding) {
            selected_resolver =
                std::make_unique<resolver::ForwardingResolver>(
                    upstream_transport,
                    resolver::DNSUpstreamEndpoint{
                        config.upstream_address,
                        config.upstream_port
                    }
                );
        }
        else {
            root_hints.emplace(config.root_hints_path);

            selected_resolver =
                std::make_unique<resolver::RecursiveResolver>(
                    upstream_transport,
                    *root_hints
                );
        }

        std::optional<resolver::DNSCache> dns_cache;
        std::optional<resolver::CachingResolver> caching_resolver;

        resolver::Resolver* active_resolver =
            selected_resolver.get();

        if (config.cache_enabled) {
            dns_cache.emplace();

            caching_resolver.emplace(
                *selected_resolver,
                *dns_cache
            );

            active_resolver = &*caching_resolver;
        }

        resolver::DNSRequestHandler dns_handler(
            *active_resolver
        );

        runtime::Reactor reactor(
            event_loop,
            config.listen_address,
            config.listen_port,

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

                        [_completion](DNSMessage _response) mutable {
                            std::optional<std::vector<std::uint8_t>>
                                encoded;

                            try {
                                encoded =
                                    dns_codec::encode_message(_response);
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

        if (config.mode == server::ResolverMode::forwarding) {
            std::cout
                << "Resolver mode: forwarding\n"
                << "Upstream DNS server: "
                << config.upstream_address
                << ':'
                << config.upstream_port
                << '\n';
        }
        else {
            std::cout
                << "Resolver mode: recursive\n"
                << "Root hints file: "
                << config.root_hints_path.string()
                << '\n';
        }

        std::cout
            << "DNS response cache: "
            << (config.cache_enabled ? "enabled" : "disabled")
            << '\n';

        std::cout << "Press Ctrl+C to stop.\n";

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
