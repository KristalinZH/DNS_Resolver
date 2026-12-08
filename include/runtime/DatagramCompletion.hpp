#ifndef DATAGRAM_COMPLETION_HPP
#define DATAGRAM_COMPLETION_HPP

#include "network/UDPSocket.hpp"
#include <cstdint>
#include <vector>

namespace runtime {

struct DatagramCompletion {
    network::UDPEndpoint destination;
    std::vector<std::uint8_t> payload;
};

}

#endif