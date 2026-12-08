#ifndef WORK_QUEUE_HPP
#define WORK_QUEUE_HPP

#include <condition_variable>
#include <stdexcept>
#include <optional>
#include <utility>
#include <mutex>
#include <queue>

namespace runtime {

template <typename T>
class WorkQueue {
public:
    WorkQueue() = default;

    WorkQueue(const WorkQueue&) = delete;
    WorkQueue& operator=(const WorkQueue&) = delete;

    void push(T task)
    {
        {
            std::lock_guard<std::mutex> lock(mutex);

            if (closed) {
                throw std::logic_error(
                    "Cannot push into a closed WorkQueue"
                );
            }

            tasks.push(std::move(task));
        }

        condition.notify_one();
    }

    [[nodiscard]]
    std::optional<T> pop()
    {
        std::unique_lock<std::mutex> lock(mutex);

        condition.wait(lock, [this] {
            return closed || !tasks.empty();
        });

        if (tasks.empty()) {
            return std::nullopt;
        }

        T task = std::move(tasks.front());
        tasks.pop();

        return task;
    }

    [[nodiscard]]
    std::optional<T> try_pop()
    {
        std::lock_guard<std::mutex> lock(mutex);

        if (tasks.empty()) {
            return std::nullopt;
        }

        T task = std::move(tasks.front());
        tasks.pop();

        return task;
    }

    void close()
    {
        {
            std::lock_guard<std::mutex> lock(mutex);
            closed = true;
        }

        condition.notify_all();
    }

private:
    std::queue<T> tasks;
    mutable std::mutex mutex;
    std::condition_variable condition;
    bool closed{false};
};

}

#endif