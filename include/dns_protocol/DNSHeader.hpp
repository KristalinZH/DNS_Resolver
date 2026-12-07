#ifndef DNS_HEADER_HPP
#define DNS_HEADER_HPP

#include <cstdint>

struct DNSHeader {
    std::uint16_t id{0};

    bool is_response{false};          // QR
    std::uint8_t opcode{0};           // OPCODE (4 bits)
    bool authoritative_answer{false}; // AA
    bool truncated{false};            // TC
    bool recursion_desired{false};    // RD
    bool recursion_available{false};  // RA
    bool reserved_bit{false};         // Reserved bit
    bool authenticated_data{false};   // AD
    bool checking_disabled{false};    // CD
    std::uint8_t response_code{0};    // RCODE (4 bits)

    std::uint16_t question_count{0};  // QDCOUNT
    std::uint16_t answer_count{0};    // ANCOUNT
    std::uint16_t authority_count{0}; // NSCOUNT
    std::uint16_t additional_count{0};// ARCOUNT
};

#endif
