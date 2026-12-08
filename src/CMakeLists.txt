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
        "resolver/DNSRequestHandler.cpp"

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

add_library(dns_runtime STATIC)

set_target_properties(dns_runtime PROPERTIES OUTPUT_NAME "dns_runtime")

target_sources(
    dns_runtime
    PRIVATE
        "network/UDPSocket.cpp"
        "runtime/EpollSelector.cpp"
        "runtime/Reactor.cpp"
        "runtime/ThreadPool.cpp"
        "runtime/EventFD.cpp"

)

target_include_directories(
    dns_runtime
    PUBLIC
        "${PROJECT_SOURCE_DIR}/include"
)

target_link_libraries(
    dns_runtime
    PRIVATE
        dns_resolver::build_options
        dns_resolver::cxx_version
        Threads::Threads
)

add_executable(dns_server)

set_target_properties(dns_server PROPERTIES OUTPUT_NAME "dns_server")

target_sources(
    dns_server
    PRIVATE
        main.cpp
)

target_link_libraries(
    dns_server
    PRIVATE
        dns_core
        dns_runtime
        dns_resolver::build_options
        dns_resolver::cxx_version
)
