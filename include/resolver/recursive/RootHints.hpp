#ifndef ROOT_HINTS_HPP
#define ROOT_HINTS_HPP

#include "resolver/UpstreamTransport.hpp"
#include "dns_protocol/DNSName.hpp"
#include <filesystem>
#include <vector>

namespace resolver {

struct RootServer {
    DNSName name;
    DNSUpstreamEndpoint endpoint;
};

class RootHints {
public:
    explicit RootHints(const std::filesystem::path& _file_path);

    [[nodiscard]]
    const std::vector<RootServer>& servers() const noexcept;

private:
    std::vector<RootServer> root_servers;
};

}

#endif
