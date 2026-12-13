#include "resolver/CachingResolver.hpp"
#include <stdexcept>
#include <utility>

namespace resolver {

CachingResolver::CachingResolver(Resolver& _resolver, DNSCache& _cache) : resolver(_resolver), cache(_cache) {}

void CachingResolver::async_resolve(DNSMessage _request, CompletionHandler _handler) {
    // A valid completion handler is required.
    if (!_handler) {
        throw std::invalid_argument(
            "CachingResolver requires a valid completion handler"
        );
    }

    // The cache supports requests containing exactly one question.
    if (_request.questions.size() == 1) {
        const DNSQuestion question = _request.questions.front();

        if (auto cached_response = cache.get(question)) {
            // Restore request-specific information.
            cached_response->header.id = _request.header.id;
            cached_response->header.recursion_desired = _request.header.recursion_desired;

            // Preserve the exact question from the current request,
            // including its original letter casing.
            cached_response->questions = _request.questions;

            _handler(std::move(*cached_response));
            return;
        }

        // Cache miss: resolve the request normally.
        resolver.async_resolve(
            std::move(_request),
            [this,
             question,
             handler = std::move(_handler)](DNSMessage _response) mutable {

                // A cache failure must not prevent DNS resolution
                // from returning its response to the client.
                try {
                    cache.put(question, _response);
                }
                catch (...) {
                    // Ignore cache errors and preserve the DNS response.
                }

                handler(std::move(_response));
            }
        );

        return;
    }

    // Requests with zero or multiple questions bypass the cache.
    resolver.async_resolve(std::move(_request), std::move(_handler));
}

}