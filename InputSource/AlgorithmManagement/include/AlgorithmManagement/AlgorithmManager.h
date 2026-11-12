#pragma once

#include "AlgorithmConnector/AlgorithmDispatcher.h"
#include "AlgorithmManagement/AlgorithmRegistry.h"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>

namespace algorithm_management
{

class AlgorithmManager final
{
public:
    using ImmutableExecution =
        std::shared_ptr<const algorithm_connector::AlgorithmExecution>;
    // Invoked on the worker thread. Keep handlers short and queue UI work to
    // the GUI thread; do not synchronously call this manager's lifecycle APIs
    // from a result handler (those operations may join the calling worker).
    using ResultHandler = std::function<void(ImmutableExecution)>;

    explicit AlgorithmManager(const AlgorithmRegistry& registry);
    AlgorithmManager(const AlgorithmManager&) = delete;
    AlgorithmManager& operator=(const AlgorithmManager&) = delete;
    ~AlgorithmManager();

    bool enable(
        const std::string& algorithmId,
        std::shared_ptr<const IAlgorithmConfiguration> configuration,
        algorithm_connector::AlgorithmWorkerConfig workerConfig,
        ResultHandler resultHandler,
        std::string& error);

    bool disable(const std::string& algorithmId, std::string& error);

    // Removes this algorithm's runtime worker. Its module definition remains
    // registered and can be enabled again later.
    bool remove(const std::string& algorithmId, std::string& error);

    bool reconfigure(
        const std::string& algorithmId,
        std::shared_ptr<const IAlgorithmConfiguration> configuration,
        std::string& error);

    std::size_t submit(
        std::shared_ptr<const adaptor::NormalizedFrame> frame);

    bool isEnabled(const std::string& algorithmId) const;
    std::size_t activeCount() const;
    algorithm_connector::AlgorithmStatus status(
        const std::string& algorithmId) const;
    algorithm_connector::AlgorithmMetrics metrics(
        const std::string& algorithmId) const;

    std::uint64_t beginSourceSession();
    std::uint64_t endSourceSession();
    std::uint64_t currentGeneration() const noexcept;

private:
    struct RuntimeState final
    {
        std::atomic<std::uint64_t> configurationEpoch{1};
        std::atomic<bool> enabled{false};
        ResultHandler resultHandler;
    };

    struct RuntimeEntry final
    {
        std::shared_ptr<const IAlgorithmModule> module;
        std::shared_ptr<const IAlgorithmConfiguration> configuration;
        std::shared_ptr<algorithm_connector::IAlgorithmConnector> connector;
        algorithm_connector::AlgorithmWorkerConfig workerConfig;
        std::shared_ptr<RuntimeState> state;
    };

    void routeResult(const algorithm_connector::AlgorithmExecution& execution);
    bool validateAndCreate(
        const std::shared_ptr<const IAlgorithmModule>& module,
        const std::shared_ptr<const IAlgorithmConfiguration>& configuration,
        std::shared_ptr<algorithm_connector::IAlgorithmConnector>& connector,
        std::string& error) const;

    const AlgorithmRegistry& registry_;
    algorithm_connector::AlgorithmDispatcher dispatcher_;
    mutable std::mutex mutex_;
    std::mutex lifecycleMutex_;
    std::unordered_map<std::string, RuntimeEntry> algorithms_;
};

} // namespace algorithm_management
