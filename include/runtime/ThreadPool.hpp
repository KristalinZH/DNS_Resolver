#ifndef THREAD_POOL_HPP
#define THREAD_POOL_HPP

#include "runtime/WorkQueue.hpp"
#include <type_traits>
#include <functional>
#include <cstddef>
#include <utility>
#include <future>
#include <memory>
#include <thread>
#include <vector>
#include <mutex>

namespace runtime {

class ThreadPool {
public:
    explicit ThreadPool(std::size_t _thread_count);

    ~ThreadPool();

    ThreadPool(const ThreadPool&) = delete;
    ThreadPool& operator=(const ThreadPool&) = delete;

    template <typename F>
    auto submit(F&& _function) -> std::future<std::invoke_result_t<F>> {
        using Result = std::invoke_result_t<F>;

        auto task = std::make_shared<std::packaged_task<Result()>>(std::forward<F>(_function));

        auto future = task->get_future();

        tasks.push([task] {(*task)();});

        return future;
    }

    void shutdown();

    [[nodiscard]]
    std::size_t thread_count() const noexcept;

private:
    void worker_loop();

    WorkQueue<std::function<void()>> tasks;
    std::vector<std::thread> workers;
    std::mutex shutdown_mutex;
};

}

#endif