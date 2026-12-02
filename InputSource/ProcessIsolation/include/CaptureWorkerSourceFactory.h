#pragma once
#include "CaptureWorkerProtocol.h"
#include "FrameSource.h"
#include <memory>
#include <string>
namespace captureipc {
std::unique_ptr<framecore::IFrameSource> createWorkerFrameSource(const SourceConfiguration&,std::string&);
}
