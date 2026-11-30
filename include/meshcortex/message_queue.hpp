#pragma once

#include <condition_variable>
#include <cstddef>
#include <deque>
#include <mutex>
#include <stdexcept>
#include <utility>

namespace meshcortex
{

template <typename T>
class MessageQueue
{
public:
    explicit MessageQueue(std::size_t capacity)
        : capacity_(capacity)
    {
        if (capacity_ == 0)
        {
            throw std::invalid_argument("queue capacity must be greater than zero");
        }
    }

    bool push(T item)
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (closed_ || items_.size() >= capacity_)
        {
            return false;
        }

        items_.push_back(std::move(item));
        available_.notify_one();
        return true;
    }

    bool pop(T &item)
    {
        std::unique_lock<std::mutex> lock(mutex_);
        available_.wait(lock, [this]
                        { return closed_ || !items_.empty(); });

        if (items_.empty())
        {
            return false;
        }

        item = std::move(items_.front());
        items_.pop_front();
        return true;
    }

    void close(bool discardPending = false)
    {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            closed_ = true;
            if (discardPending)
            {
                items_.clear();
            }
        }
        available_.notify_all();
    }

    std::size_t size() const
    {
        std::lock_guard<std::mutex> lock(mutex_);
        return items_.size();
    }

private:
    const std::size_t capacity_;
    mutable std::mutex mutex_;
    std::condition_variable available_;
    std::deque<T> items_;
    bool closed_{false};
};

}
