#include "cache/DNSCache.hpp"
#include <functional>
#include <algorithm>
#include <optional>
#include <cstdint>
#include <utility>
#include <cctype>
#include <string>

namespace resolver {

namespace {

std::size_t hash_dns_name(const DNSName& _name)
{
    std::string normalized = _name.to_string();

    std::transform(
        normalized.begin(),
        normalized.end(),
        normalized.begin(),
        [](unsigned char character) {
            return static_cast<char>(std::tolower(character));
        }
    );

    return std::hash<std::string>{}(normalized);
}

void decrease_section_ttls(std::vector<DNSResourceRecord>& _records, std::uint32_t _elapsed_seconds) {
    for (auto& record : _records) {
        // OPT is an EDNS pseudo-record.
        // Its TTL field contains EDNS metadata, not a regular TTL.
        if (record.type == DNSType::OPT) {
            continue;
        }

        if (record.ttl > _elapsed_seconds) {
            record.ttl -= _elapsed_seconds;
        } else {
            record.ttl = 0;
        }
    }
}

void decrease_response_ttls(DNSMessage& _response, std::uint32_t _elapsed_seconds) {
    decrease_section_ttls(_response.answers, _elapsed_seconds);
    decrease_section_ttls(_response.authorities, _elapsed_seconds);
    decrease_section_ttls(_response.additionals, _elapsed_seconds);
}

// Reads one uncompressed DNS wire-format name.
// Returns the offset immediately after the terminating zero byte.
std::optional<std::size_t> skip_wire_name(const std::vector<std::uint8_t>& _data, std::size_t _offset) {
    while (_offset < _data.size()) {
        const std::uint8_t length = _data[_offset++];

        if (length == 0) {
            return _offset;
        }

        // Compression pointers and reserved label encodings
        // are not expected here because the codec expands SOA names.
        if ((length & 0xC0) != 0 || length > 63) {
            return std::nullopt;
        }

        if (_offset + length > _data.size()) {
            return std::nullopt;
        }

        _offset += length;
    }

    return std::nullopt;
}

// SOA RDATA consists of:
// MNAME | RNAME | SERIAL | REFRESH | RETRY | EXPIRE | MINIMUM
//
// The final five fields are 32-bit unsigned integers.
// This function extracts MINIMUM.
std::optional<std::uint32_t> get_soa_minimum(const std::vector<std::uint8_t>& _rdata) {
    auto offset = skip_wire_name(_rdata, 0);

    if (!offset.has_value()) {
        return std::nullopt;
    }

    offset = skip_wire_name(_rdata, *offset);

    if (!offset.has_value()) {
        return std::nullopt;
    }

    // Five 32-bit fields must remain.
    constexpr std::size_t SOA_FIELDS_SIZE = 5 * 4;

    if (_rdata.size() - *offset != SOA_FIELDS_SIZE) {
        return std::nullopt;
    }

    // MINIMUM is the last 32-bit field.
    const std::size_t minimum_offset = *offset + 16;

    const std::uint32_t minimum =
        (static_cast<std::uint32_t>(_rdata[minimum_offset]) << 24)
        | (static_cast<std::uint32_t>(_rdata[minimum_offset + 1]) << 16)
        | (static_cast<std::uint32_t>(_rdata[minimum_offset + 2]) << 8)
        | static_cast<std::uint32_t>(_rdata[minimum_offset + 3]);

    return minimum;
}

std::optional<std::uint32_t> get_negative_ttl(const DNSMessage& _response, const DNSQuestion& _question) {
    std::optional<std::uint32_t> result;

    for (const auto& record : _response.authorities) {
        if (record.type != DNSType::SOA
            || record.record_class != _question.record_class) {
            continue;
        }

        // The SOA owner must be an ancestor of the queried name.
        if (!_question.name.is_subdomain_of(record.name)) {
            continue;
        }

        const auto soa_minimum = get_soa_minimum(record.rdata);

        if (!soa_minimum.has_value()) {
            continue;
        }

        const std::uint32_t ttl = std::min(
            record.ttl,
            *soa_minimum
        );

        if (!result.has_value() || ttl < *result) {
            result = ttl;
        }
    }

    return result;
}

void normalize_negative_soa_ttls(DNSMessage& _response, const DNSQuestion& _question) {
    for (auto& record : _response.authorities) {
        if (record.type != DNSType::SOA
            || record.record_class != _question.record_class) {
            continue;
        }

        if (!_question.name.is_subdomain_of(record.name)) {
            continue;
        }

        const auto soa_minimum = get_soa_minimum(record.rdata);

        if (!soa_minimum.has_value()) {
            continue;
        }

        record.ttl = std::min(record.ttl, *soa_minimum);
    }
}

}

// ---------------------------------------------------------
// CacheKey
// ---------------------------------------------------------

bool DNSCache::CacheKey::operator==(const CacheKey& _other) const {
    return name == _other.name
        && type == _other.type
        && record_class == _other.record_class;
}

std::size_t DNSCache::CacheKeyHash::operator()(const CacheKey& _key) const {
    std::size_t result = hash_dns_name(_key.name);

    result ^= std::hash<unsigned int>{}(
        static_cast<unsigned int>(_key.type)
    ) + 0x9e3779b9 + (result << 6) + (result >> 2);

    result ^= std::hash<unsigned int>{}(
        static_cast<unsigned int>(_key.record_class)
    ) + 0x9e3779b9 + (result << 6) + (result >> 2);

    return result;
}

// ---------------------------------------------------------
// NegativeCacheKey
// ---------------------------------------------------------

bool DNSCache::NegativeCacheKey::operator==(const NegativeCacheKey& _other) const {
    return name == _other.name
        && query_type == _other.query_type
        && record_class == _other.record_class;
}

std::size_t DNSCache::NegativeCacheKeyHash::operator()(const NegativeCacheKey& _key) const {
    std::size_t result = hash_dns_name(_key.name);

    if (_key.query_type.has_value()) {
        result ^= std::hash<unsigned int>{}(
            static_cast<unsigned int>(*_key.query_type)
        ) + 0x9e3779b9 + (result << 6) + (result >> 2);
    } else {
        // Distinguishes NXDOMAIN from any concrete QTYPE.
        result ^= std::hash<unsigned int>{}(0xFFFFFFFFu)
            + 0x9e3779b9 + (result << 6) + (result >> 2);
    }

    result ^= std::hash<unsigned int>{}(
        static_cast<unsigned int>(_key.record_class)
    ) + 0x9e3779b9 + (result << 6) + (result >> 2);

    return result;
}

// ---------------------------------------------------------
// Construction
// ---------------------------------------------------------

DNSCache::DNSCache(std::size_t _max_entries) : max_entries(_max_entries) {}

// ---------------------------------------------------------
// Size and eviction
// ---------------------------------------------------------

std::size_t DNSCache::total_size_locked() const noexcept {
    return entries.size() + negative_entries.size();
}

void DNSCache::evict_oldest_entry_locked() {
    if (total_size_locked() == 0) {
        return;
    }

    auto oldest_positive = entries.end();
    auto oldest_negative = negative_entries.end();

    for (auto it = entries.begin(); it != entries.end(); ++it) {
        if (oldest_positive == entries.end() || it->second.inserted_at < oldest_positive->second.inserted_at) {
            oldest_positive = it;
        }
    }

    for (auto it = negative_entries.begin();
         it != negative_entries.end();
         ++it) {
        if (oldest_negative == negative_entries.end() || it->second.inserted_at < oldest_negative->second.inserted_at) {
            oldest_negative = it;
        }
    }

    if (oldest_positive == entries.end()) {
        negative_entries.erase(oldest_negative);
        return;
    }

    if (oldest_negative == negative_entries.end()) {
        entries.erase(oldest_positive);
        return;
    }

    if (oldest_positive->second.inserted_at <= oldest_negative->second.inserted_at) {
        entries.erase(oldest_positive);
    } else {
        negative_entries.erase(oldest_negative);
    }
}

void DNSCache::remove_conflicting_entries_locked(const DNSQuestion& _question, bool _is_nxdomain) {
    for (auto it = entries.begin(); it != entries.end();) {
        const bool same_name = it->first.name == _question.name;

        const bool same_class = it->first.record_class == _question.record_class;

        const bool same_type = it->first.type == _question.type;

        if (same_name && same_class && (_is_nxdomain || same_type)) {
            it = entries.erase(it);
        } else {
            ++it;
        }
    }

    for (auto it = negative_entries.begin();
         it != negative_entries.end();) {
        const bool same_name = it->first.name == _question.name;

        const bool same_class = it->first.record_class == _question.record_class;

        const bool applies_to_name = !it->first.query_type.has_value();

        const bool same_type = it->first.query_type == _question.type;

        if (same_name && same_class && (_is_nxdomain || applies_to_name || same_type)) {
            it = negative_entries.erase(it);
        } else {
            ++it;
        }
    }
}

// ---------------------------------------------------------
// Get
// ---------------------------------------------------------

std::optional<DNSMessage> DNSCache::get(const DNSQuestion& _question) {
    std::lock_guard lock(mutex);

    const auto now = Clock::now();

    const auto make_result = [&](auto& _entries, auto _iterator)
        -> std::optional<DNSMessage> {
        if (_iterator->second.expires_at <= now) {
            _entries.erase(_iterator);
            return std::nullopt;
        }

        DNSMessage response = _iterator->second.response;

        const auto elapsed =
            std::chrono::duration_cast<std::chrono::seconds>(
                now - _iterator->second.inserted_at
            ).count();

        const auto elapsed_seconds = static_cast<std::uint32_t>(std::max<std::int64_t>(0, elapsed));

        decrease_response_ttls(response, elapsed_seconds);

        return response;
    };

    // 1. Look for an exact positive response.
    const CacheKey positive_key{
        _question.name,
        _question.type,
        _question.record_class
    };

    auto positive_it = entries.find(positive_key);

    if (positive_it != entries.end()) {
        return make_result(entries, positive_it);
    }

    // 2. Look for a type-specific negative response (NODATA).
    const NegativeCacheKey nodata_key{
        _question.name,
        _question.type,
        _question.record_class
    };

    auto nodata_it = negative_entries.find(nodata_key);

    if (nodata_it != negative_entries.end()) {
        return make_result(negative_entries, nodata_it);
    }

    // 3. Look for a name-wide negative response (NXDOMAIN).
    const NegativeCacheKey nxdomain_key{
        _question.name,
        std::nullopt,
        _question.record_class
    };

    auto nxdomain_it = negative_entries.find(nxdomain_key);

    if (nxdomain_it != negative_entries.end()) {
        return make_result(negative_entries, nxdomain_it);
    }

    return std::nullopt;
}

// ---------------------------------------------------------
// Put
// ---------------------------------------------------------

void DNSCache::put(const DNSQuestion& _question, const DNSMessage& _response) {
    if (max_entries == 0
        || !_response.header.is_response
        || _response.header.truncated
        || _response.questions.size() != 1) {
        return;
    }

    const DNSQuestion& response_question = _response.questions.front();

    if (response_question.name != _question.name
        || response_question.type != _question.type
        || response_question.record_class != _question.record_class) {
        return;
    }

    const auto now = Clock::now();

    // -----------------------------------------------------
    // Negative response: NXDOMAIN
    // -----------------------------------------------------

    if (_response.header.response_code == 3 && _response.answers.empty()) {

        const auto negative_ttl = get_negative_ttl(_response, _question);

        if (!negative_ttl.has_value() || *negative_ttl == 0) {
            return;
        }

        const NegativeCacheKey key{
            _question.name,
            std::nullopt,
            _question.record_class
        };

        std::lock_guard lock(mutex);

        remove_conflicting_entries_locked(_question, true);

        while (total_size_locked() >= max_entries) {
            evict_oldest_entry_locked();
        }

        DNSMessage cached_response = _response;
        normalize_negative_soa_ttls(cached_response, _question);

        negative_entries.insert_or_assign(
            key,
            CacheEntry{
                std::move(cached_response),
                now,
                now + std::chrono::seconds(*negative_ttl)
            }
        );

        return;
    }

    // -----------------------------------------------------
    // Negative response: NODATA
    // -----------------------------------------------------

    if (_response.header.response_code == 0 && _response.answers.empty()) {

        const auto negative_ttl = get_negative_ttl(_response, _question);

        if (!negative_ttl.has_value() || *negative_ttl == 0) {
            return;
        }

        const NegativeCacheKey key{
            _question.name,
            _question.type,
            _question.record_class
        };

        std::lock_guard lock(mutex);

        remove_conflicting_entries_locked(_question, false);

        while (total_size_locked() >= max_entries) {
            evict_oldest_entry_locked();
        }

        DNSMessage cached_response = _response;
        normalize_negative_soa_ttls(cached_response, _question);

        negative_entries.insert_or_assign(
            key,
            CacheEntry{
                std::move(cached_response),
                now,
                now + std::chrono::seconds(*negative_ttl)
            }
        );

        return;
    }

    // -----------------------------------------------------
    // Positive response
    // -----------------------------------------------------

    if (_response.header.response_code != 0 || _response.answers.empty()) {
        return;
    }

    std::optional<std::uint32_t> minimum_ttl;

    const auto inspect_records = [&](const auto& _records) {
        for (const auto& record : _records) {
            // OPT is not a cacheable resource record.
            if (record.type == DNSType::OPT) {
                continue;
            }

            if (!minimum_ttl.has_value() || record.ttl < *minimum_ttl) {
                minimum_ttl = record.ttl;
            }
        }
    };

    inspect_records(_response.answers);
    inspect_records(_response.authorities);
    inspect_records(_response.additionals);

    if (!minimum_ttl.has_value() || *minimum_ttl == 0) {
        return;
    }

    const CacheKey key{
        _question.name,
        _question.type,
        _question.record_class
    };

    std::lock_guard lock(mutex);

    remove_conflicting_entries_locked(_question, false);

    while (total_size_locked() >= max_entries) {
        evict_oldest_entry_locked();
    }

    entries.insert_or_assign(
        key,
        CacheEntry{
            _response,
            now,
            now + std::chrono::seconds(*minimum_ttl)
        }
    );
}

// ---------------------------------------------------------
// Remove expired
// ---------------------------------------------------------

std::size_t DNSCache::remove_expired() {
    std::lock_guard lock(mutex);

    const auto now = Clock::now();
    std::size_t removed_count = 0;

    for (auto it = entries.begin(); it != entries.end();) {
        if (it->second.expires_at <= now) {
            it = entries.erase(it);
            ++removed_count;
        } else {
            ++it;
        }
    }

    for (auto it = negative_entries.begin();
         it != negative_entries.end();) {
        if (it->second.expires_at <= now) {
            it = negative_entries.erase(it);
            ++removed_count;
        } else {
            ++it;
        }
    }

    return removed_count;
}

// ---------------------------------------------------------
// Clear
// ---------------------------------------------------------

void DNSCache::clear() {
    std::lock_guard lock(mutex);

    entries.clear();
    negative_entries.clear();
}

// ---------------------------------------------------------
// Size
// ---------------------------------------------------------

std::size_t DNSCache::size() const {
    std::lock_guard lock(mutex);

    return total_size_locked();
}

}
