#ifndef SERVER_CONFIG_HPP
#define SERVER_CONFIG_HPP

#include <cstdint>
#include <filesystem>
#include <string>

namespace server {

enum class ResolverMode {
    forwarding,
    recursive
};

struct ServerConfig {
    ResolverMode mode{ResolverMode::recursive};

    std::string listen_address{"127.0.0.1"};
    std::uint16_t listen_port{5353};

    std::string upstream_address{"8.8.8.8"};
    std::uint16_t upstream_port{53};

    std::filesystem::path root_hints_path{"config/named.root"};

    bool cache_enabled{true};

    std::size_t thread_count{4};
};

}

#endif
