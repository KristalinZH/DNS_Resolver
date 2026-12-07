#include "dns_protocol/DNSQuestion.hpp"
#include <utility>

DNSQuestion::DNSQuestion(
    DNSName name,
    DNSType type,
    DNSClass record_class
)
    : name(std::move(name)),
      type(type),
      record_class(record_class){}
