#ifndef DNS_NAME_HPP
#define DNS_NAME_HPP

#include <string>
#include <vector>
#include <cstddef>
#include <string_view>

class DNSName {
public:
    explicit DNSName(std::string_view name);

    [[nodiscard]]
    std::string to_string() const;

    [[nodiscard]]
    bool is_root() const noexcept;

    [[nodiscard]]
    bool is_subdomain_of(const DNSName& other) const noexcept;

    [[nodiscard]]
    std::size_t label_count() const noexcept;

    [[nodiscard]]
    const std::vector<std::string>& get_labels() const noexcept;

    [[nodiscard]]
    bool operator==(const DNSName& other) const noexcept;

private:
    std::vector<std::string> labels;
};

#endif
