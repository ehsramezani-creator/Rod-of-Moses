#include "AlgorithmManagement/AlgorithmManager.h"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <source_location>
#include <functional>
#include <memory>
#include <string>
#include <thread>
#include <utility>

namespace
{
using namespace std::chrono_literals;
using namespace algorithm_management;

void check(
    bool condition,
    const std::source_location& location = std::source_location::current())
{
    if (!condition)
    {
        std::fprintf(stderr, "AlgorithmManager test assertion failed at %s:%u\\n",
            location.file_name(), location.line());
        std::fflush(stderr);
        std::abort();
    }
}

class TestConfiguration final : public IAlgorithmConfiguration
{
public:
    explicit TestConfiguration(std::string id, bool initializeSucceeds = true)
        : id_(std::move(id)), initializeSucceeds_(initializeSucceeds) {}

    std::string_view typeId() const noexcept override { return id_; }
    std::uint32_t schemaVersion() const noexcept override { return 1; }
    bool initializeSucceeds() const noexcept { return initializeSucceeds_; }

private:
    std::string id_;
    bool initializeSucceeds_ = true;
};

class TestConnector final : public algorithm_connector::IAlgorithmConnector
{
public:
    TestConnector(std::string id, bool initializeSucceeds)
        : initializeSucceeds_(initializeSucceeds)
    {
        descriptor_.id = std::move(id);
        descriptor_.displayName = descriptor_.id;
    }

    const algorithm_connector::AlgorithmDescriptor& descriptor() const noexcept override
    {
        return descriptor_;
    }

    bool initialize() override { return initializeSucceeds_; }

    algorithm_connector::AlgorithmExecution process(
        const algorithm_connector::AlgorithmInput& input) override
    {
        processed.fetch_add(1, std::memory_order_relaxed);
        algorithm_connector::AlgorithmExecution execution;
        execution.result.succeeded = true;
        execution.result.inputSequence = input.frame->sequence;
        return execution;
    }

    void shutdown() noexcept override {}
    algorithm_connector::AlgorithmStatus status() const noexcept override { return {}; }

    std::atomic<std::uint64_t> processed{0};

private:
    algorithm_connector::AlgorithmDescriptor descriptor_;
    bool initializeSucceeds_ = true;
};

class TestModule final : public IAlgorithmModule
{
public:
    explicit TestModule(std::string id) : id_(std::move(id))
    {
        descriptor_.id = id_;
        descriptor_.displayName = id_;
        descriptor_.moduleVersion = "1.0.0";
    }

    const AlgorithmModuleDescriptor& descriptor() const noexcept override
    {
        return descriptor_;
    }

    std::unique_ptr<IAlgorithmSettingsPage> createSettingsPage() const override
    {
        return {};
    }

    std::shared_ptr<algorithm_connector::IAlgorithmConnector> createConnector(
        std::shared_ptr<const IAlgorithmConfiguration> configuration) const override
    {
        const auto typed = std::dynamic_pointer_cast<const TestConfiguration>(
            std::move(configuration));
        if (!typed)
            return {};
        return std::make_shared<TestConnector>(
            id_, typed->initializeSucceeds());
    }

private:
    std::string id_;
    AlgorithmModuleDescriptor descriptor_;
};

bool waitFor(const std::function<bool()>& predicate)
{
    const auto deadline = std::chrono::steady_clock::now() + 2s;
    while (std::chrono::steady_clock::now() < deadline)
    {
        if (predicate())
            return true;
        std::this_thread::sleep_for(2ms);
    }
    return predicate();
}

std::shared_ptr<const adaptor::NormalizedFrame> makeFrame(std::uint64_t sequence)
{
    auto frame = std::make_shared<adaptor::NormalizedFrame>();
    frame->image = cv::Mat(2, 2, CV_8UC3, cv::Scalar(0, 0, 0));
    frame->pixelFormat = adaptor::PixelFormat::BGR8;
    frame->colorSpace = adaptor::ColorSpace::BGR;
    frame->sourceName = "AlgorithmManagerTest";
    frame->sequence = sequence;
    return frame;
}

void testIndependentLifecycleEpochFilteringAndDynamicRemoval()
{
    AlgorithmRegistry registry;
    std::string error;
    check(registry.registerModule(std::make_shared<TestModule>("alpha"), error));
    check(registry.registerModule(std::make_shared<TestModule>("beta"), error));
    check(registry.registerModule(std::make_shared<TestModule>("gamma"), error));

    std::atomic<std::uint64_t> alphaResults{0};
    std::atomic<std::uint64_t> betaResults{0};
    std::atomic<std::uint64_t> gammaResults{0};
    std::atomic<std::uint64_t> betaEpoch{0};
    AlgorithmManager manager(registry);

    const auto config = [](const std::string& id)
    {
        return std::make_shared<const TestConfiguration>(id);
    };
    const auto handler = [](std::atomic<std::uint64_t>& count,
                            std::atomic<std::uint64_t>* epoch)
    {
        return [&count, epoch](AlgorithmManager::ImmutableExecution result)
        {
            if (epoch)
                epoch->store(result->result.configurationEpoch,
                    std::memory_order_release);
            count.fetch_add(1, std::memory_order_relaxed);
        };
    };

    check(manager.enable("alpha", config("alpha"), {}, handler(alphaResults, nullptr), error));
    check(manager.enable("beta", config("beta"), {}, handler(betaResults, &betaEpoch), error));
    check(manager.enable("gamma", config("gamma"), {}, handler(gammaResults, nullptr), error));
    check(manager.activeCount() == 3);

    check(manager.submit(makeFrame(1)) == 3);
    check(waitFor([&]
    {
        return alphaResults.load() == 1 && betaResults.load() == 1 &&
               gammaResults.load() == 1;
    }));
    check(betaEpoch.load() == 1);

    check(manager.disable("alpha", error));
    check(!manager.isEnabled("alpha"));
    check(manager.activeCount() == 2);
    check(manager.submit(makeFrame(2)) == 2);
    check(waitFor([&]
    {
        return betaResults.load() == 2 && gammaResults.load() == 2;
    }));
    check(alphaResults.load() == 1);

    auto replacementConfig = config("beta");
    check(manager.reconfigure("beta", replacementConfig, error));
    check(manager.isEnabled("beta"));
    check(manager.submit(makeFrame(3)) == 2);
    check(waitFor([&]
    {
        return betaResults.load() == 3 && gammaResults.load() == 3;
    }));
    check(betaEpoch.load() == 2);

    check(manager.remove("gamma", error));
    check(manager.submit(makeFrame(4)) == 1);
    check(waitFor([&] { return betaResults.load() == 4; }));
    check(gammaResults.load() == 3);

    check(manager.remove("alpha", error));
    check(manager.remove("beta", error));
    check(manager.activeCount() == 0);
}

void testValidationAndWorkerStartFailureAreScoped()
{
    AlgorithmRegistry registry;
    std::string error;
    check(registry.registerModule(std::make_shared<TestModule>("healthy"), error));
    check(registry.registerModule(std::make_shared<TestModule>("broken"), error));

    std::atomic<std::uint64_t> healthyResults{0};
    AlgorithmManager manager(registry);
    auto callback = [&healthyResults](AlgorithmManager::ImmutableExecution)
    {
        healthyResults.fetch_add(1, std::memory_order_relaxed);
    };

    check(manager.enable("healthy",
        std::make_shared<const TestConfiguration>("healthy"), {},
        callback, error));

    check(!manager.enable("broken",
        std::make_shared<const TestConfiguration>("wrong-type"), {},
        {}, error));
    check(!manager.isEnabled("broken"));

    check(!manager.enable("broken",
        std::make_shared<const TestConfiguration>("broken", false), {},
        {}, error));
    check(!manager.isEnabled("broken"));
    check(manager.isEnabled("healthy"));
    check(manager.activeCount() == 1);

    check(manager.submit(makeFrame(10)) == 1);
    check(waitFor([&] { return healthyResults.load() == 1; }));
    check(manager.remove("healthy", error));
}

} // namespace

int main()
{
    testIndependentLifecycleEpochFilteringAndDynamicRemoval();
    testValidationAndWorkerStartFailureAreScoped();
    return 0;
}
