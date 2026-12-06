#pragma once

#ifdef _WIN32

#include "AsyncFrameState.h"

#include <Windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>

#include <memory>

namespace webcam_detail
{

// Creates the private Source Reader callback with its initial COM reference.
// The caller owns that reference and must call Release().
[[nodiscard]] IMFSourceReaderCallback* createAsyncSourceReaderCallback(
    std::shared_ptr<AsyncFrameState> state) noexcept;

} // namespace webcam_detail

#endif // _WIN32
