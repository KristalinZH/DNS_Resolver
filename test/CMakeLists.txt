add_executable(dns_tests)

target_link_libraries(
    dns_tests
    PRIVATE
        dns_core
        dns_network
        dns_runtime
        dns_resolution
        dns_transport
        Catch2::Catch2WithMain
        dns_resolver::build_options
        dns_resolver::cxx_version
)

target_sources(
    dns_tests
    PRIVATE
        "dns_protocol/DNSNameTests.cpp"
        "dns_protocol/DNSTypesTests.cpp"
        "dns_protocol/DNSHeaderTests.cpp"
        "dns_protocol/DNSQuestionTests.cpp"
        "dns_protocol/DNSResourceRecordTests.cpp"
        "dns_protocol/DNSMessageTests.cpp"
        "dns_codec/DNSNameCodecTests.cpp"
        "dns_codec/DNSHeaderCodecTests.cpp"
        "dns_codec/DNSQuestionCodecTests.cpp"
        "dns_codec/DNSResourceRecordCodecTests.cpp"
        "dns_codec/DNSMessageCodecTests.cpp"
        "network/UDPSocketTests.cpp"
        "runtime/EpollSelectorTests.cpp"
        "runtime/ReactorTests.cpp"
        "resolver/DNSRequestHandlerTests.cpp"
        "integration/DNSUDPIntegrationTests.cpp"
        "runtime/WorkQueueTests.cpp"
        "runtime/ThreadPoolTests.cpp"
        "runtime/EventFDTests.cpp"
        "integration/EventFDEpollIntegrationTests.cpp"
        "integration/ReactorCompletionIntegrationTests.cpp"
        "runtime/EventLoopTests.cpp"
        "runtime/TimerQueueTests.cpp"
        "transport/UDPUpstreamTransportTests.cpp"
        "resolver/forwarding/ForwardingResolverTests.cpp"
        "resolver/recursive/RootHintsTests.cpp"
        "resolver/recursive/RecursiveResolverTests.cpp"
)

catch_discover_tests(dns_tests ADD_TAGS_AS_LABELS)
