#pragma once
#include "CaptureWorkerProtocol.h"
#include "FrameSource.h"
#include <memory>
#include <string>
namespace captureipc {
std::unique_ptr<framecore::IFrameSource> createWorkerFrameSource(const SourceConfiguration&,std::string&);
#ifdef _WIN32
bool validateDirectWindowIdentity(const SourceConfiguration&) noexcept;
#endif
}
