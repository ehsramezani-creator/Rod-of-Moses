#include "AlgorithmConnector/AlgorithmExecution.h"

#include <cstdlib>
#include <memory>
#include <string_view>

namespace
{

void check(bool condition)
{
    if (!condition)
        std::abort();
}

class SampleOutput final : public algorithm_connector::IAlgorithmOutput
{
public:
    std::string_view typeId() const noexcept override
    {
        return "test.sample-output";
    }

    std::uint32_t schemaVersion() const noexcept override
    {
        return 1;
    }
};

void testOutputIdentityAndVersion()
{
    const SampleOutput output;
    check(output.typeId() == "test.sample-output");
    check(output.schemaVersion() == 1);
}

void testExecutionRetainsSharedPayloadOwnership()
{
    std::weak_ptr<const algorithm_connector::IAlgorithmOutput> observer;
    {
        auto payload = std::make_shared<SampleOutput>();
        observer = payload;

        algorithm_connector::AlgorithmExecution execution;
        execution.output = std::move(payload);

        check(!observer.expired());
        check(execution.output->typeId() == "test.sample-output");
    }
    check(observer.expired());
}

} // namespace

int main()
{
    testOutputIdentityAndVersion();
    testExecutionRetainsSharedPayloadOwnership();
    return 0;
}
