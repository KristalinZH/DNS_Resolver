#include "dns_codec/DNSMessageCodec.hpp"
#include "network/UDPSocket.hpp"
#include "resolver/DNSRequestHandler.hpp"
#include "runtime/Reactor.hpp"
#include <exception>
#include <iostream>
#include <optional>
#include <cstdint>
#include <string>
#include <vector>
#include <span>

int main(int argc, char* argv[])
{
    const std::string address = argc >= 2 ? argv[1] : "127.0.0.1";

    std::uint16_t port = 5353;

    if (argc >= 3) {
        try {
            const unsigned long parsedPort = std::stoul(argv[2]);

            if (parsedPort == 0 || parsedPort > 65535) {
                std::cerr << "Invalid port number\n";
                return 1;
            }

            port = static_cast<std::uint16_t>(parsedPort);
        }
        catch (const std::exception&) {
            std::cerr << "Invalid port number\n";
            return 1;
        }
    }

    try {
        resolver::DNSRequestHandler dnsHandler;

        runtime::Reactor reactor(
            address,
            port,
            [&dnsHandler](
                std::span<const std::uint8_t> packet,
                const network::UDPEndpoint&
            ) -> std::optional<std::vector<std::uint8_t>>
            {
                try {
                    const auto request =
                        dns_codec::decode_message(packet);

                    const auto response =
                        dnsHandler.handle(request);

                    return dns_codec::encode_message(response);
                }
                catch (const std::exception& error) {
                    std::cerr
                        << "Failed to process DNS packet: "
                        << error.what()
                        << '\n';

                    return std::nullopt;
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

        reactor.run();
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