# ============================================================
# DNS Core
# ============================================================

add_library(dns_core STATIC)

set_target_properties(dns_core PROPERTIES OUTPUT_NAME "dns_core")

target_sources(
    dns_core
    PRIVATE
        "dns_protocol/DNSName.cpp"
        "dns_protocol/DNSQuestion.cpp"
        "dns_codec/DNSNameCodec.cpp"
        "dns_codec/DNSHeaderCodec.cpp"
        "dns_codec/DNSQuestionCodec.cpp"
        "dns_codec/DNSResourceRecordCodec.cpp"
        "dns_codec/DNSMessageCodec.cpp"
)

target_include_directories(
    dns_core
    PUBLIC
        "${PROJECT_SOURCE_DIR}/include"
)

target_link_libraries(
    dns_core
    PRIVATE
        dns_resolver::build_options
        dns_resolver::cxx_version
)


# ============================================================
# DNS Network
# ============================================================

add_library(dns_network STATIC)

set_target_properties(dns_network PROPERTIES OUTPUT_NAME "dns_network")

target_sources(
    dns_network
    PRIVATE
        "network/UDPSocket.cpp"
)

target_include_directories(
    dns_network
    PUBLIC
        "${PROJECT_SOURCE_DIR}/include"
)

target_link_libraries(
    dns_network
    PRIVATE
        dns_resolver::build_options
        dns_resolver::cxx_version
)


# ============================================================
# DNS Runtime
# ============================================================

add_library(dns_runtime STATIC)

set_target_properties(dns_runtime PROPERTIES OUTPUT_NAME "dns_runtime")

target_sources(
    dns_runtime
    PRIVATE
        "runtime/EpollSelector.cpp"
        "runtime/Reactor.cpp"
        "runtime/ThreadPool.cpp"
        "runtime/EventFD.cpp"
        "runtime/EventLoop.cpp"
        "runtime/TimerQueue.cpp"
)

target_include_directories(
    dns_runtime
    PUBLIC
        "${PROJECT_SOURCE_DIR}/include"
)

target_link_libraries(
    dns_runtime
    PUBLIC
        dns_network
    PRIVATE
        dns_resolver::build_options
        dns_resolver::cxx_version
        Threads::Threads
)


# ============================================================
# DNS Resolution
# ============================================================

add_library(dns_resolution STATIC)

set_target_properties(dns_resolution PROPERTIES OUTPUT_NAME "dns_resolution")

target_sources(
    dns_resolution
    PRIVATE
        "resolver/DNSRequestHandler.cpp"
        "resolver/forwarding/ForwardingResolver.cpp"
        "resolver/recursive/RootHints.cpp"
        "resolver/recursive/RecursiveResolver.cpp"
        "cache/DNSCache.cpp"
        "resolver/CachingResolver.cpp"
)

target_include_directories(
    dns_resolution
    PUBLIC
        "${PROJECT_SOURCE_DIR}/include"
)

target_link_libraries(
    dns_resolution
    PUBLIC
        dns_core
    PRIVATE
        dns_resolver::build_options
        dns_resolver::cxx_version
)


# ============================================================
# DNS Transport
# ============================================================

add_library(dns_transport STATIC)

set_target_properties(dns_transport PROPERTIES OUTPUT_NAME "dns_transport")

target_sources(
    dns_transport
    PRIVATE
        "transport/UDPUpstreamTransport.cpp"
)

target_include_directories(
    dns_transport
    PUBLIC
        "${PROJECT_SOURCE_DIR}/include"
)

target_link_libraries(
    dns_transport
    PUBLIC
        dns_resolution
        dns_core
        dns_network
        dns_runtime
    PRIVATE
        dns_resolver::build_options
        dns_resolver::cxx_version
)


# ============================================================
# DNS Server Config
# ============================================================

add_library(dns_server_config STATIC)

target_sources(
    dns_server_config
    PRIVATE
        server/CommandLineParser.cpp
)

target_include_directories(
    dns_server_config
    PUBLIC
        "${PROJECT_SOURCE_DIR}/include"
)

target_link_libraries(
    dns_server_config
    PUBLIC
        dns_resolver::build_options
        dns_resolver::cxx_version
)


# ============================================================
# DNS Server
# ============================================================

add_executable(dns_server)

set_target_properties(dns_server PROPERTIES OUTPUT_NAME "dns_server")

target_sources(
    dns_server
    PRIVATE
        "server/main.cpp"
)

target_link_libraries(
    dns_server
    PRIVATE
        dns_core
        dns_network
        dns_runtime
        dns_resolution
        dns_transport
        dns_server_config
        dns_resolver::build_options
        dns_resolver::cxx_version
)
