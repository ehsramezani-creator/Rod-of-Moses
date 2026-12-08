#include "AlgorithmConnector/SourceSessionGate.h"

#include <chrono>
#include <cstdlib>
#include <future>
#include <mutex>

namespace
{
using namespace std::chrono_literals;

void check(bool value)
{
    if (!value)
        std::abort();
}

void testGenerationAdvancesAndRunsTransitionAction()
{
    algorithm_connector::SourceSessionGate gate;
    int transitions = 0;

    check(gate.transition([&] { ++transitions; }) == 1);
    check(gate.transition([&] { ++transitions; }) == 2);
    check(gate.generation().load(std::memory_order_acquire) == 2);
    check(transitions == 2);
}

void testTransitionWaitsForInFlightProcessing()
{
    algorithm_connector::SourceSessionGate gate;
    std::unique_lock processingLock(gate.processingMutex());
    auto transition = std::async(std::launch::async, [&]
    {
        return gate.transition([] {});
    });

    check(transition.wait_for(30ms) == std::future_status::timeout);
    processingLock.unlock();
    check(transition.get() == 1);
    check(!gate.transitionPending().load(std::memory_order_acquire));
}

} // namespace

int main()
{
    testGenerationAdvancesAndRunsTransitionAction();
    testTransitionWaitsForInFlightProcessing();
    return 0;
}
