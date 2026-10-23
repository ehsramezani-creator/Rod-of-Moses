#include "FramePipeline.h"

#include <stdexcept>
#include <utility>

namespace framecore
{

FramePipeline::FramePipeline(std::size_t capacity)
    : capacity_(capacity)
{
    if (capacity_ == 0)
    {
        throw std::invalid_argument("FramePipeline capacity must be at least 1.");
    }
}

bool FramePipeline::push(StandardFrame frame)
{
    if (!frame.isValid())
    {
        return false;
    }

    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (closed_)
        {
            return false;
        }

        if (queue_.size() == capacity_)
        {
            queue_.pop_front();
            ++droppedOldest_;
        }

        queue_.push_back(std::move(frame));
        ++pushed_;
    }

    available_.notify_one();
    return true;
}

bool FramePipeline::tryPop(StandardFrame& frame)
{
    std::lock_guard<std::mutex> lock(mutex_);

    if (queue_.empty())
    {
        return false;
    }

    frame = std::move(queue_.front());
    queue_.pop_front();
    ++popped_;
    return true;
}

bool FramePipeline::waitPop(
    StandardFrame& frame,
    std::chrono::milliseconds timeout)
{
    std::unique_lock<std::mutex> lock(mutex_);

    const bool ready = available_.wait_for(
        lock,
        timeout,
        [this] { return closed_ || !queue_.empty(); });

    if (!ready || queue_.empty())
    {
        return false;
    }

    frame = std::move(queue_.front());
    queue_.pop_front();
    ++popped_;
    return true;
}

void FramePipeline::clear()
{
    std::lock_guard<std::mutex> lock(mutex_);
    queue_.clear();
}

void FramePipeline::close() noexcept
{
    {
        std::lock_guard<std::mutex> lock(mutex_);
        closed_ = true;
    }
    available_.notify_all();
}

FramePipeline::Stats FramePipeline::stats() const
{
    std::lock_guard<std::mutex> lock(mutex_);

    return Stats{
        pushed_,
        popped_,
        droppedOldest_,
        queue_.size(),
        capacity_,
        closed_
    };
}

} // namespace framecore
