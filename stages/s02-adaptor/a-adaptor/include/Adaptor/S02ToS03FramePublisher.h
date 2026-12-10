#pragma once
#include "Adaptor/NormalizedFrame.h"
#include "RodOfMoses/Contracts/S02ToS03/FrameV1.h"
#include <memory>
#include <string>
namespace adaptor {
class S02ToS03FramePublisher final {
public:
    static std::shared_ptr<const rod::contracts::s02s03::FrameV1> publish(
        const NormalizedFrame& frame, std::string opaqueSessionId);
};
}
