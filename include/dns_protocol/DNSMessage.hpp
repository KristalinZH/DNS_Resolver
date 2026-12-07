#ifndef DNS_MESSAGE_HPP
#define DNS_MESSAGE_HPP

#include "DNSHeader.hpp"
#include "DNSQuestion.hpp"
#include "DNSResourceRecord.hpp"
#include <vector>

struct DNSMessage {
    DNSHeader header;

    std::vector<DNSQuestion> questions;
    std::vector<DNSResourceRecord> answers;
    std::vector<DNSResourceRecord> authorities;
    std::vector<DNSResourceRecord> additionals;
};

#endif
