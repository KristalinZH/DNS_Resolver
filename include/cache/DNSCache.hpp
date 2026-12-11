#ifndef DNS_CACHE_HPP
#define DNS_CACHE_HPP

#include "dns_protocol/DNSMessage.hpp"
#include <unordered_map>
#include <cstddef>
#include <optional>
#include <chrono>
#include <mutex>

namespace resolver {

class DNSCache {
public:
    using Clock = std::chrono::steady_clock;

    explicit DNSCache(
        std::size_t _max_entries = 10000
    );

    [[nodiscard]]
    std::optional<DNSMessage> get(
        const DNSQuestion& _question
    );

    void put(
        const DNSQuestion& _question,
        const DNSMessage& _response
    );

    std::size_t remove_expired();

    void clear();

    [[nodiscard]]
    std::size_t size() const;

private:
    struct CacheKey {
        DNSName name;
        DNSType type;
        DNSClass record_class;

        bool operator==(const CacheKey& _other) const;
    };

    struct CacheKeyHash {
        std::size_t operator()(const CacheKey& _key) const;
    };

    struct CacheEntry {
        DNSMessage response;
        Clock::time_point inserted_at;
        Clock::time_point expires_at;
    };

    std::unordered_map<CacheKey, CacheEntry, CacheKeyHash> entries;

    const std::size_t max_entries;

    mutable std::mutex mutex;
};

}

#endif
