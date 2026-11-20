#include "AlgorithmManagement/AlgorithmRegistry.h"

#include <atomic>
#include <cstdint>
#include <cstdlib>
#include <memory>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

namespace
{

using namespace algorithm_management;

void check(bool condition)
{
    if (!condition)
        std::abort();
}

class TestModule final : public IAlgorithmModule
{
public:
    explicit TestModule(std::string id, std::uint32_t apiVersion = AlgorithmManagementApiVersion)
    {
        descriptor_.id = std::move(id);
        descriptor_.displayName = descriptor_.id;
        descriptor_.moduleVersion = "1.0.0";
        descriptor_.requiredApiVersion = apiVersion;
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
        std::shared_ptr<const IAlgorithmConfiguration>) const override
    {
        return {};
    }

private:
    AlgorithmModuleDescriptor descriptor_;
};

void testRegistrationAndLookup()
{
    AlgorithmRegistry registry;
    std::string error;
    auto module = std::make_shared<TestModule>("sample");

    check(registry.registerModule(module, error));
    check(error.empty());
    check(registry.size() == 1);
    check(registry.find("sample") == module);
    check(!registry.find("missing"));
}

void testRejectsNullAndInvalidDescriptors()
{
    AlgorithmRegistry registry;
    std::string error;

    check(!registry.registerModule(nullptr, error));
    check(!error.empty());

    auto invalid = std::make_shared<TestModule>("");
    check(!registry.registerModule(invalid, error));
    check(registry.size() == 0);
}

void testRejectsDuplicateIds()
{
    AlgorithmRegistry registry;
    std::string error;

    check(registry.registerModule(std::make_shared<TestModule>("duplicate"), error));
    check(!registry.registerModule(std::make_shared<TestModule>("duplicate"), error));
    check(registry.size() == 1);
}

void testRejectsIncompatibleApiVersion()
{
    AlgorithmRegistry registry;
    std::string error;
    auto incompatible = std::make_shared<TestModule>(
        "future-api", AlgorithmManagementApiVersion + 1);

    check(!registry.registerModule(incompatible, error));
    check(!error.empty());
    check(registry.size() == 0);
}

void testEnumerationIsDeterministic()
{
    AlgorithmRegistry registry;
    std::string error;

    check(registry.registerModule(std::make_shared<TestModule>("zeta"), error));
    check(registry.registerModule(std::make_shared<TestModule>("alpha"), error));
    check(registry.registerModule(std::make_shared<TestModule>("middle"), error));

    const auto items = registry.descriptors();
    check(items.size() == 3);
    check(items[0].id == "alpha");
    check(items[1].id == "middle");
    check(items[2].id == "zeta");
}

void testConcurrentRegistrationAndReadAccess()
{
    AlgorithmRegistry registry;
    std::atomic<bool> done{false};
    std::thread reader([&]
    {
        while (!done.load(std::memory_order_acquire))
        {
            (void)registry.size();
            (void)registry.find("module-10");
            (void)registry.descriptors();
        }
    });

    for (int i = 0; i < 100; ++i)
    {
        std::string error;
        check(registry.registerModule(
            std::make_shared<TestModule>("module-" + std::to_string(i)), error));
    }

    done.store(true, std::memory_order_release);
    reader.join();
    check(registry.size() == 100);
}

} // namespace

int main()
{
    testRegistrationAndLookup();
    testRejectsNullAndInvalidDescriptors();
    testRejectsDuplicateIds();
    testRejectsIncompatibleApiVersion();
    testEnumerationIsDeterministic();
    testConcurrentRegistrationAndReadAccess();
    return 0;
}
