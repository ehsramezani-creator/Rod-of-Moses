#include "AlgorithmManagement/AlgorithmManager.h"

#include <exception>
#include <limits>
#include <string_view>
#include <stdexcept>
#include <utility>

namespace algorithm_management
{

AlgorithmManager::AlgorithmManager(std::shared_ptr<const AlgorithmRegistry> registry)
    : registry_(std::move(registry))
{
    if (!registry_)
        throw std::invalid_argument("AlgorithmManager requires an owned registry.");

    dispatcher_.setResultHandler(
        [this](const algorithm_connector::AlgorithmExecution& execution)
        {
            routeResult(execution);
        });
}

AlgorithmManager::~AlgorithmManager()
{
    std::lock_guard lifecycleLock(lifecycleMutex_);
    {
        std::lock_guard lock(mutex_);
        for (auto& [id, entry] : algorithms_)
        {
            (void)id;
            entry.state->enabled.store(false, std::memory_order_release);
            const auto epoch = entry.state->configurationEpoch.load(
                std::memory_order_relaxed);
            if (epoch != std::numeric_limits<std::uint64_t>::max())
                entry.state->configurationEpoch.store(epoch + 1,
                    std::memory_order_release);
        }
    }
    dispatcher_.stop();
}

bool AlgorithmManager::validateAndCreate(
    const std::shared_ptr<const IAlgorithmModule>& module,
    const std::shared_ptr<const IAlgorithmConfiguration>& configuration,
    std::shared_ptr<algorithm_connector::IAlgorithmConnector>& connector,
    std::string& error) const
{
    error.clear();
    connector.reset();

    if (!module || !configuration)
    {
        error = "Algorithm module and configuration are required.";
        return false;
    }

    try
    {
        if (!module->validateConfiguration(*configuration, error))
            return false;
    }
    catch (const std::exception& exception)
    {
        error = std::string("Configuration validation failed: ") + exception.what();
        return false;
    }
    catch (...)
    {
        error = "Configuration validation failed with an unknown exception.";
        return false;
    }

    try
    {
        connector = module->createConnector(configuration);
    }
    catch (const std::exception& exception)
    {
        error = std::string("Connector creation failed: ") + exception.what();
        return false;
    }
    catch (...)
    {
        error = "Connector creation failed with an unknown exception.";
        return false;
    }

    if (!connector || !connector->descriptor().isValid() ||
        connector->descriptor().id != module->descriptor().id)
    {
        connector.reset();
        error = "The module created a null connector or a connector with a mismatched algorithm ID.";
        return false;
    }

    // AlgorithmManager is the application-facing managed lifecycle boundary.
    // Never admit a legacy connector whose synchronous process() cannot honor
    // cancellation once entered; compatibility must not silently enter this path.
    if (!connector->supportsCooperativeCancellation())
    {
        connector.reset();
        error = "The connector does not support cooperative cancellation and is ineligible for the managed bounded-lifecycle path.";
        return false;
    }
    return true;
}

bool AlgorithmManager::enable(
    const std::string& algorithmId,
    std::shared_ptr<const IAlgorithmConfiguration> configuration,
    algorithm_connector::AlgorithmWorkerConfig workerConfig,
    ResultHandler resultHandler,
    std::string& error)
{
    std::lock_guard lifecycleLock(lifecycleMutex_);
    error.clear();

    const auto module = registry_->find(algorithmId);
    if (!module)
    {
        error = "Algorithm module is not registered.";
        return false;
    }

    std::shared_ptr<algorithm_connector::IAlgorithmConnector> connector;
    if (!validateAndCreate(module, configuration, connector, error))
        return false;

    RuntimeEntry entry;
    entry.module = module;
    entry.configuration = std::move(configuration);
    entry.connector = connector;
    entry.workerConfig = workerConfig;
    try
    {
        entry.state = std::make_shared<RuntimeState>();
        entry.state->resultHandler = std::move(resultHandler);
        std::lock_guard lock(mutex_);
        if (algorithms_.contains(algorithmId))
        {
            error = "This algorithm already has a runtime entry.";
            return false;
        }
        algorithms_.emplace(algorithmId, entry);
    }
    catch (const std::exception& exception)
    {
        error = std::string("Could not allocate the algorithm runtime entry: ") +
            exception.what();
        return false;
    }
    catch (...)
    {
        error = "Could not allocate the algorithm runtime entry.";
        return false;
    }

    bool registered = false;
    try
    {
        registered = dispatcher_.addConnector(connector, workerConfig) &&
            dispatcher_.setConfigurationEpoch(algorithmId, 1);
    }
    catch (const std::exception& exception)
    {
        error = std::string("Dispatcher worker registration failed: ") +
            exception.what();
    }
    catch (...)
    {
        error = "Dispatcher worker registration failed with an unknown exception.";
    }
    if (!registered)
    {
        dispatcher_.removeConnector(algorithmId);
        std::lock_guard lock(mutex_);
        algorithms_.erase(algorithmId);
        if (error.empty())
            error = "Dispatcher rejected the algorithm worker registration.";
        return false;
    }

    entry.state->enabled.store(true, std::memory_order_release);
    if (!dispatcher_.startConnector(algorithmId))
    {
        entry.state->enabled.store(false, std::memory_order_release);
        dispatcher_.removeConnector(algorithmId);
        std::lock_guard lock(mutex_);
        algorithms_.erase(algorithmId);
        error = "Algorithm worker failed to start; other algorithms were left running.";
        return false;
    }
    return true;
}

bool AlgorithmManager::enable(
    const std::string& algorithmId,
    std::string& error)
{
    std::lock_guard lifecycleLock(lifecycleMutex_);
    error.clear();

    RuntimeEntry entry;
    {
        std::lock_guard lock(mutex_);
        const auto it = algorithms_.find(algorithmId);
        if (it == algorithms_.end())
        {
            error = "Algorithm has no retained runtime entry; provide a configuration to create it.";
            return false;
        }
        entry = it->second;
    }

    if (entry.state->enabled.load(std::memory_order_acquire))
    {
        error = "Algorithm is already logically enabled.";
        return false;
    }

    const auto currentEpoch = entry.state->configurationEpoch.load(
        std::memory_order_acquire);
    if (currentEpoch == std::numeric_limits<std::uint64_t>::max())
    {
        error = "Configuration epoch is exhausted; refusing to wrap it.";
        return false;
    }

    const auto activationEpoch = currentEpoch + 1;
    if (!dispatcher_.setConfigurationEpoch(algorithmId, activationEpoch))
    {
        error = "Dispatcher could not update the stopped worker configuration epoch.";
        return false;
    }

    entry.state->configurationEpoch.store(activationEpoch,
        std::memory_order_release);
    entry.state->enabled.store(true, std::memory_order_release);
    if (!dispatcher_.startConnector(algorithmId))
    {
        entry.state->enabled.store(false, std::memory_order_release);
        error = "Retained algorithm worker failed to restart; other algorithms were left running.";
        return false;
    }
    return true;
}

bool AlgorithmManager::disable(
    const std::string& algorithmId,
    std::string& error)
{
    std::lock_guard lifecycleLock(lifecycleMutex_);
    error.clear();

    RuntimeEntry entry;
    {
        std::lock_guard lock(mutex_);
        const auto it = algorithms_.find(algorithmId);
        if (it == algorithms_.end())
        {
            error = "Algorithm has no runtime entry.";
            return false;
        }
        entry = it->second;
    }

    if (!entry.state->enabled.exchange(false, std::memory_order_acq_rel))
        return true;

    const auto currentEpoch = entry.state->configurationEpoch.load(
        std::memory_order_acquire);
    if (currentEpoch == std::numeric_limits<std::uint64_t>::max())
    {
        entry.state->enabled.store(true, std::memory_order_release);
        error = "Configuration epoch is exhausted; refusing to wrap it.";
        return false;
    }
    const auto invalidatedEpoch = currentEpoch + 1;
    entry.state->configurationEpoch.store(invalidatedEpoch,
        std::memory_order_release);

    const bool stopped = dispatcher_.stopConnector(algorithmId);
    if (!stopped)
    {
        entry.state->configurationEpoch.store(currentEpoch, std::memory_order_release);
        entry.state->enabled.store(true, std::memory_order_release);
        error = "Dispatcher could not stop the requested algorithm worker; its previous state was retained.";
        return false;
    }
    if (!dispatcher_.setConfigurationEpoch(algorithmId, invalidatedEpoch))
    {
        error = "Worker stopped, but its invalidated configuration epoch could not be stored.";
        return false;
    }
    return true;
}

bool AlgorithmManager::remove(
    const std::string& algorithmId,
    std::string& error)
{
    std::lock_guard lifecycleLock(lifecycleMutex_);
    error.clear();

    RuntimeEntry entry;
    {
        std::lock_guard lock(mutex_);
        const auto it = algorithms_.find(algorithmId);
        if (it == algorithms_.end())
        {
            error = "Algorithm has no runtime entry.";
            return false;
        }
        entry = it->second;
    }

    if (entry.state->enabled.exchange(false, std::memory_order_acq_rel))
    {
        const auto currentEpoch = entry.state->configurationEpoch.load(
            std::memory_order_acquire);
        if (currentEpoch == std::numeric_limits<std::uint64_t>::max())
        {
            entry.state->enabled.store(true, std::memory_order_release);
            error = "Configuration epoch is exhausted; refusing to wrap it.";
            return false;
        }
        entry.state->configurationEpoch.store(currentEpoch + 1,
            std::memory_order_release);
        if (!dispatcher_.stopConnector(algorithmId))
        {
            entry.state->configurationEpoch.store(currentEpoch, std::memory_order_release);
            entry.state->enabled.store(true, std::memory_order_release);
            error = "Dispatcher could not stop the requested algorithm worker; its previous state was retained.";
            return false;
        }
    }

    if (!dispatcher_.removeConnector(algorithmId))
    {
        error = "Dispatcher could not remove the stopped algorithm worker.";
        return false;
    }

    std::lock_guard lock(mutex_);
    algorithms_.erase(algorithmId);
    return true;
}

bool AlgorithmManager::reconfigure(
    const std::string& algorithmId,
    std::shared_ptr<const IAlgorithmConfiguration> configuration,
    std::string& error)
{
    std::lock_guard lifecycleLock(lifecycleMutex_);
    error.clear();

    RuntimeEntry oldEntry;
    {
        std::lock_guard lock(mutex_);
        const auto it = algorithms_.find(algorithmId);
        if (it == algorithms_.end())
        {
            error = "Algorithm has no runtime entry.";
            return false;
        }
        oldEntry = it->second;
    }

    std::shared_ptr<algorithm_connector::IAlgorithmConnector> replacement;
    if (!validateAndCreate(oldEntry.module, configuration, replacement, error))
        return false;

    const bool wasEnabled = oldEntry.state->enabled.exchange(
        false, std::memory_order_acq_rel);
    const auto currentEpoch = oldEntry.state->configurationEpoch.load(
        std::memory_order_acquire);
    if (currentEpoch >= std::numeric_limits<std::uint64_t>::max() - 1)
    {
        oldEntry.state->enabled.store(wasEnabled, std::memory_order_release);
        error = "Configuration epoch is exhausted; refusing to wrap it.";
        return false;
    }

    const auto replacementEpoch = currentEpoch + 1;
    oldEntry.state->configurationEpoch.store(replacementEpoch,
        std::memory_order_release);

    if (wasEnabled && !dispatcher_.stopConnector(algorithmId))
    {
        oldEntry.state->configurationEpoch.store(currentEpoch, std::memory_order_release);
        oldEntry.state->enabled.store(true, std::memory_order_release);
        error = "Could not stop the current worker; its previous configuration remains active.";
        return false;
    }

    if (!dispatcher_.removeConnector(algorithmId))
    {
        bool restored = !wasEnabled;
        if (wasEnabled)
        {
            restored = dispatcher_.setConfigurationEpoch(algorithmId, replacementEpoch);
            if (restored)
            {
                oldEntry.state->configurationEpoch.store(replacementEpoch, std::memory_order_release);
                oldEntry.state->enabled.store(true, std::memory_order_release);
                restored = dispatcher_.startConnector(algorithmId);
            }
        }
        if (!restored)
            oldEntry.state->enabled.store(false, std::memory_order_release);
        error = restored
            ? "Could not detach the old connector; the previous configuration was restarted."
            : "Could not detach or restart the old connector; the algorithm remains disabled.";
        return false;
    }

    const auto restoreOldConnector = [&](std::string_view reason) -> bool
    {
        const auto rollbackEpoch = replacementEpoch + 1;
        bool added = false;
        try
        {
            added = dispatcher_.addConnector(
                oldEntry.connector, oldEntry.workerConfig);
        }
        catch (...)
        {
            added = false;
        }
        const bool epochSet = added &&
            dispatcher_.setConfigurationEpoch(algorithmId, rollbackEpoch);
        bool restarted = false;
        if (epochSet && wasEnabled)
        {
            oldEntry.state->configurationEpoch.store(rollbackEpoch,
                std::memory_order_release);
            oldEntry.state->enabled.store(true, std::memory_order_release);
            restarted = dispatcher_.startConnector(algorithmId);
        }
        else if (epochSet)
        {
            oldEntry.state->configurationEpoch.store(rollbackEpoch,
                std::memory_order_release);
        }

        if (epochSet && (!wasEnabled || restarted))
        {
            error = std::string(reason) + " Previous configuration was restored.";
            return true;
        }

        oldEntry.state->enabled.store(false, std::memory_order_release);
        error = std::string(reason) +
            " Rollback could not fully restore the previous worker; the algorithm remains disabled.";
        return false;
    };

    bool replacementRegistered = false;
    try
    {
        replacementRegistered = dispatcher_.addConnector(
            replacement, oldEntry.workerConfig) &&
            dispatcher_.setConfigurationEpoch(algorithmId, replacementEpoch);
    }
    catch (...)
    {
        replacementRegistered = false;
    }
    if (!replacementRegistered)
    {
        dispatcher_.removeConnector(algorithmId);
        restoreOldConnector("Replacement registration failed.");
        return false;
    }

    if (wasEnabled)
    {
        oldEntry.state->enabled.store(true, std::memory_order_release);
        if (!dispatcher_.startConnector(algorithmId))
        {
            oldEntry.state->enabled.store(false, std::memory_order_release);
            dispatcher_.removeConnector(algorithmId);
            restoreOldConnector("Replacement worker failed to start.");
            return false;
        }
    }

    {
        std::lock_guard lock(mutex_);
        auto it = algorithms_.find(algorithmId);
        if (it != algorithms_.end())
        {
            it->second.configuration = std::move(configuration);
            it->second.connector = std::move(replacement);
        }
    }
    return true;
}

std::size_t AlgorithmManager::submit(
    std::shared_ptr<const rod::contracts::s02s03::FrameV1> frame)
{
    return dispatcher_.submit(std::move(frame));
}

bool AlgorithmManager::isEnabled(const std::string& algorithmId) const
{
    std::lock_guard lock(mutex_);
    const auto it = algorithms_.find(algorithmId);
    return it != algorithms_.end() &&
        it->second.state->enabled.load(std::memory_order_acquire);
}

std::size_t AlgorithmManager::activeCount() const
{
    std::lock_guard lock(mutex_);
    std::size_t count = 0;
    for (const auto& [id, entry] : algorithms_)
    {
        (void)id;
        if (entry.state->enabled.load(std::memory_order_acquire))
            ++count;
    }
    return count;
}

algorithm_connector::AlgorithmStatus AlgorithmManager::status(
    const std::string& algorithmId) const
{
    return dispatcher_.status(algorithmId);
}

algorithm_connector::AlgorithmMetrics AlgorithmManager::metrics(
    const std::string& algorithmId) const
{
    return dispatcher_.metrics(algorithmId);
}

std::uint64_t AlgorithmManager::beginSourceSession()
{
    return dispatcher_.beginSourceSession();
}

std::uint64_t AlgorithmManager::endSourceSession()
{
    return dispatcher_.endSourceSession();
}

std::uint64_t AlgorithmManager::currentGeneration() const noexcept
{
    return dispatcher_.currentGeneration();
}

void AlgorithmManager::routeResult(
    const algorithm_connector::AlgorithmExecution& execution)
{
    std::shared_ptr<RuntimeState> state;
    {
        std::lock_guard lock(mutex_);
        const auto it = algorithms_.find(execution.result.algorithmId);
        if (it == algorithms_.end())
            return;
        state = it->second.state;
    }

    if (!state->enabled.load(std::memory_order_acquire) ||
        state->configurationEpoch.load(std::memory_order_acquire) !=
            execution.result.configurationEpoch ||
        execution.result.generation != dispatcher_.currentGeneration())
        return;

    const auto handler = state->resultHandler;
    if (!handler)
        return;

    try
    {
        handler(std::make_shared<const algorithm_connector::AlgorithmExecution>(
            execution));
    }
    catch (...)
    {
        // Observers cannot terminate a worker or affect peer algorithms.
    }
}

} // namespace algorithm_management
