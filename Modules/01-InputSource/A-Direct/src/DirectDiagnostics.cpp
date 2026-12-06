#include "DirectDiagnostics.h"

#include <cstddef>
#include <string>

namespace framecore
{
namespace
{
std::string formatHresult(std::uint32_t value)
{
    constexpr char digits[] = "0123456789ABCDEF";
    std::string result(8, '0');
    for (int index = 7; index >= 0; --index)
    {
        result[static_cast<std::size_t>(index)] = digits[value & 0x0F];
        value >>= 4;
    }
    return result;
}

std::string formatTiming(const detail::OperationTiming& operation)
{
    const auto calls = operation.calls.load(std::memory_order_relaxed);
    const auto maxNs = operation.maxDurationNanoseconds.load(std::memory_order_relaxed);
    return std::to_string(calls) + " calls/" + std::to_string(maxNs) + "ns max";
}
}

std::string DirectDiagnostics::summary() const
{
    return "FrameArrived=" +
        std::to_string(framesArrived.load(std::memory_order_relaxed)) +
        "; readStage=" +
        std::to_string(lastReadStage.load(std::memory_order_relaxed)) +
        "; OpenHRESULT=0x" +
        formatHresult(static_cast<std::uint32_t>(
            lastOpenError.load(std::memory_order_relaxed))) +
        "; HRESULT=0x" +
        formatHresult(static_cast<std::uint32_t>(
            lastError.load(std::memory_order_relaxed))) +
        "; CleanupHRESULT=0x" +
        formatHresult(static_cast<std::uint32_t>(
            lastCleanupError.load(std::memory_order_relaxed))) +
        "; open={" + formatTiming(open) + "}" +
        "; read={" + formatTiming(read) + "}" +
        "; TryGetNextFrame={" + formatTiming(tryGetNextFrame) + "}" +
        "; Map={" + formatTiming(readbackMap) + "}" +
        "; Unmap={" + formatTiming(unmap) + "}" +
        "; CopyResource={" + formatTiming(copyResource) + "}" +
        "; Recreate={" + formatTiming(framePoolRecreate) + "}" +
        "; FrameArrivedUnregister={" + formatTiming(frameArrivedUnregister) + "}" +
        "; SessionClose={" + formatTiming(sessionClose) + "}" +
        "; FramePoolClose={" + formatTiming(framePoolClose) + "}" +
        "; close={" + formatTiming(close) + "}";
}

} // namespace framecore
