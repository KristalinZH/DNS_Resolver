#include "cache/DNSCache.hpp"
#include <functional>
#include <algorithm>
#include <cstdint>
#include <chrono>
#include <string>

namespace resolver {

DNSCache::DNSCache(std::size_t _max_entries) : max_entries(_max_entries) {}

bool DNSCache::CacheKey::operator==(const CacheKey& _other) const {
    return name == _other.name &&
           type == _other.type &&
           record_class == _other.record_class;
}

std::size_t DNSCache::CacheKeyHash::operator()(const CacheKey& _key) const {
    std::string normalized_name = _key.name.to_string();

    // DNS names are case-insensitive.
    // Normalize ASCII uppercase letters before hashing.
    for (char& character : normalized_name) {
        const auto value = static_cast<unsigned char>(character);

        if (value >= 'A' && value <= 'Z') {
            character = static_cast<char>(value + ('a' - 'A'));
        }
    }

    std::size_t result = std::hash<std::string>{}(normalized_name);

    const auto combine = [&result](std::size_t _value) {
        result ^= _value +
            0x9e3779b9 +
            (result << 6) +
            (result >> 2);
    };

    combine(std::hash<std::uint16_t>{}(
        static_cast<std::uint16_t>(_key.type)
    ));

    combine(std::hash<std::uint16_t>{}(
        static_cast<std::uint16_t>(_key.record_class)
    ));

    return result;
}

std::optional<DNSMessage> DNSCache::get(const DNSQuestion& _question) {
    std::lock_guard<std::mutex> lock(mutex);

    const CacheKey key{
        _question.name,
        _question.type,
        _question.record_class
    };

    const auto iterator = entries.find(key);

    if (iterator == entries.end()) {
        return std::nullopt;
    }

    const auto now = Clock::now();

    if (now >= iterator->second.expires_at) {
        entries.erase(iterator);
        return std::nullopt;
    }

    DNSMessage response = iterator->second.response;

    const auto elapsed = std::chrono::duration_cast<
        std::chrono::seconds
    >(now - iterator->second.inserted_at).count();

    const auto update_ttl = [elapsed](
        DNSResourceRecord& _record
    ) {
        if (elapsed >= static_cast<std::int64_t>(_record.ttl)) {
            _record.ttl = 0;
        } else {
            _record.ttl -= static_cast<std::uint32_t>(elapsed);
        }
    };

    for (auto& record : response.answers) {
        update_ttl(record);
    }

    for (auto& record : response.authorities) {
        update_ttl(record);
    }

    for (auto& record : response.additionals) {
        update_ttl(record);
    }

    return response;
}

void DNSCache::put(const DNSQuestion& _question, const DNSMessage& _response) {
    // Do not cache unsuccessful or empty responses.
    if (!_response.header.is_response ||
        _response.header.response_code != 0 ||
        _response.answers.empty()) {
        return;
    }

    // The response must correspond to the requested question.
    if (_response.questions.size() != 1) {
        return;
    }

    const auto& response_question = _response.questions.front();

    if (response_question.name != _question.name ||
        response_question.type != _question.type ||
        response_question.record_class != _question.record_class) {
        return;
    }

    // Find the smallest TTL in all resource-record sections.
    std::uint32_t minimum_ttl = UINT32_MAX;

    const auto inspect_records = [&minimum_ttl](
        const std::vector<DNSResourceRecord>& _records
    ) {
        for (const auto& record : _records) {
            minimum_ttl = std::min(minimum_ttl, record.ttl);
        }
    };

    inspect_records(_response.answers);
    inspect_records(_response.authorities);
    inspect_records(_response.additionals);

    // A response containing a zero-TTL record must not be cached.
    if (minimum_ttl == 0 || minimum_ttl == UINT32_MAX) {
        return;
    }

    if (max_entries == 0) {
        return;
    }

    const auto now = Clock::now();

    const CacheKey key{
        _question.name,
        _question.type,
        _question.record_class
    };

    const CacheEntry entry{
        _response,
        now,
        now + std::chrono::seconds(minimum_ttl)
    };

    std::lock_guard<std::mutex> lock(mutex);

    // Updating an existing entry counts as a new insertion.
    if (entries.find(key) == entries.end() &&
        entries.size() >= max_entries) {

        const auto oldest = std::min_element(
            entries.begin(),
            entries.end(),
            [](
                const auto& _left,
                const auto& _right
            ) {
                return _left.second.inserted_at <
                       _right.second.inserted_at;
            }
        );

        if (oldest != entries.end()) {
            entries.erase(oldest);
        }
    }

    entries.insert_or_assign(key, entry);
}

std::size_t DNSCache::remove_expired() {
    std::lock_guard<std::mutex> lock(mutex);

    const auto now = Clock::now();
    std::size_t removed_count = 0;

    for (auto iterator = entries.begin();
         iterator != entries.end();) {

        if (now >= iterator->second.expires_at) {
            iterator = entries.erase(iterator);
            ++removed_count;
        } else {
            ++iterator;
        }
    }

    return removed_count;
}

void DNSCache::clear() {
    std::lock_guard<std::mutex> lock(mutex);
    entries.clear();
}

std::size_t DNSCache::size() const {
    std::lock_guard<std::mutex> lock(mutex);
    return entries.size();
}

}
