#include "resolver/CachingResolver.hpp"
#include <utility>

namespace resolver {

CachingResolver::CachingResolver(Resolver& _resolver, DNSCache& _cache) : resolver(_resolver), cache(_cache){}

void CachingResolver::async_resolve(DNSMessage _request, CompletionHandler _handler)
{

    if (_request.questions.size() == 1) {
        const DNSQuestion question = _request.questions.front();

        if (auto cached_response = cache.get(question)) {
            cached_response->header.id = _request.header.id;
            cached_response->header.recursion_desired =
                _request.header.recursion_desired;

            _handler(std::move(*cached_response));
            return;
        }

        resolver.async_resolve(
            std::move(_request),
            [this, question, handler = std::move(_handler)](
                DNSMessage _response
            ) mutable {
                try {
                    cache.put(question, _response);
                }
                catch (...) {

                }

                handler(std::move(_response));
            }
        );

        return;
    }

    resolver.async_resolve(
        std::move(_request),
        std::move(_handler)
    );
}

}