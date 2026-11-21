#pragma once

#include <QObject>
#include <QThread>

#include <exception>
#include <functional>
#include <memory>
#include <utility>

namespace inputsource
{
class LifecycleTaskRunner final : public QObject
{
public:
    using Task = std::function<void()>;
    using Completion = std::function<void(std::exception_ptr)>;

    explicit LifecycleTaskRunner(QObject* parent = nullptr)
        : QObject(parent)
    {
    }

    ~LifecycleTaskRunner() override
    {
        Q_ASSERT_X(thread_ == nullptr, "LifecycleTaskRunner",
            "The owner must outlive the running task and its queued completion.");
    }

    bool start(Task task, Completion completion)
    {
        if (thread_ || !task)
            return false;

        const auto failure = std::make_shared<std::exception_ptr>();
        auto* thread = QThread::create([task = std::move(task), failure]() mutable
        {
            try
            {
                task();
            }
            catch (...)
            {
                *failure = std::current_exception();
            }
        });

        thread_ = thread;
        thread->setParent(this);
        connect(thread, &QThread::finished, this,
            [this, thread, failure, completion = std::move(completion)]() mutable
        {
            // finished is delivered only after run() returns; wait() here
            // confirms termination and cannot wait for a running task.
            thread->wait();
            if (thread_ == thread)
                thread_ = nullptr;
            thread->deleteLater();

            if (completion)
                completion(*failure);
        }, Qt::QueuedConnection);
        thread->start();
        return true;
    }

    bool isRunning() const noexcept
    {
        // Remains true until the GUI-thread completion callback has run.
        return thread_ != nullptr;
    }

private:
    QThread* thread_ = nullptr;
};
} // namespace inputsource
