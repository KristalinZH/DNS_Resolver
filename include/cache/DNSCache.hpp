#ifndef DNS_CACHE_HPP
#define DNS_CACHE_HPP

#include "dns_protocol/DNSMessage.hpp"
#include <unordered_map>
#include <optional>
#include <cstddef>
#include <cstdint>
#include <chrono>
#include <mutex>

namespace resolver {

class DNSCache {
public:
    using Clock = std::chrono::steady_clock;

    explicit DNSCache(std::size_t _max_entries = 10000);

    [[nodiscard]]
    std::optional<DNSMessage> get(const DNSQuestion& _question);

    void put(const DNSQuestion& _question, const DNSMessage& _response);

    std::size_t remove_expired();

    void clear();

    [[nodiscard]]
    std::size_t size() const;

private:
    // Positive cache key:
    // QNAME + QTYPE + QCLASS.
    struct CacheKey {
        DNSName name;
        DNSType type;
        DNSClass record_class;

        bool operator==(const CacheKey& _other) const;
    };

    struct CacheKeyHash {
        std::size_t operator()(const CacheKey& _key) const;
    };

    // Negative cache key:
    // NXDOMAIN: QNAME + QCLASS (query_type = nullopt).
    // NODATA:   QNAME + QTYPE + QCLASS.
    struct NegativeCacheKey {
        DNSName name;
        std::optional<DNSType> query_type;
        DNSClass record_class;

        bool operator==(const NegativeCacheKey& _other) const;
    };

    struct NegativeCacheKeyHash {
        std::size_t operator()(const NegativeCacheKey& _key) const;
    };

    struct CacheEntry {
        DNSMessage response;
        Clock::time_point inserted_at;
        Clock::time_point expires_at;
    };

    using PositiveEntries = std::unordered_map<CacheKey, CacheEntry, CacheKeyHash>;

    using NegativeEntries =std::unordered_map<NegativeCacheKey, CacheEntry, NegativeCacheKeyHash>;

    [[nodiscard]]
    std::size_t total_size_locked() const noexcept;

    // Removes the oldest entry across both caches.
    // The mutex must already be locked.
    void evict_oldest_entry_locked();

    // Removes entries that conflict with a newly inserted
    // positive or negative response.
    // The mutex must already be locked.
    void remove_conflicting_entries_locked(const DNSQuestion& _question, bool _is_nxdomain);

    PositiveEntries entries;
    NegativeEntries negative_entries;

    const std::size_t max_entries;

    mutable std::mutex mutex;
};

}

#endif
