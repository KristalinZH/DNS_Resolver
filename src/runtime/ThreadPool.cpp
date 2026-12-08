#include "runtime/ThreadPool.hpp"
#include <stdexcept>

namespace runtime {

ThreadPool::ThreadPool(std::size_t _thread_count) {
    if (_thread_count == 0) {
        throw std::invalid_argument(
            "ThreadPool requires at least one worker thread"
        );
    }

    workers.reserve(_thread_count);

    try {
        for (std::size_t i = 0; i < _thread_count; ++i) {
            workers.emplace_back([this] {
                worker_loop();
            });
        }
    }
    catch (...) {
        tasks.close();

        for (auto& worker : workers) {
            if (worker.joinable()) {
                worker.join();
            }
        }

        throw;
    }
}

ThreadPool::~ThreadPool() {
    shutdown();
}

void ThreadPool::worker_loop() {
    while (auto task = tasks.pop()) {
        (*task)();
    }
}

void ThreadPool::shutdown() {
    std::lock_guard<std::mutex> lock(shutdown_mutex);

    tasks.close();

    for (auto& worker : workers) {
        if (worker.joinable()) {
            worker.join();
        }
    }

    workers.clear();
}

std::size_t ThreadPool::thread_count() const noexcept {
    return workers.size();
}

}
