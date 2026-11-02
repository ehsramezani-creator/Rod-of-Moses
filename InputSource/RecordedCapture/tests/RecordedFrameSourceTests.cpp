#include "RecordedFrameSource.h"

#include <iostream>
#include <string>

namespace
{

int failures = 0;

void check(bool condition, const std::string& description)
{
    if (condition)
    {
        std::cout << "[PASS] " << description << '\n';
    }
    else
    {
        std::cerr << "[FAIL] " << description << '\n';
        ++failures;
    }
}

void testSourceNameAndPath()
{
    recorded::RecordedFrameSource source("sample.mp4");

    check(source.name() == "Recorded",
          "Source name is Recorded");

    check(source.filePath() == "sample.mp4",
          "File path is preserved");

    check(!source.isOpened(),
          "Source starts closed");
}

void testDescriptorIdentifiesRecordedFileSource()
{
    recorded::RecordedFrameSource source("videos/sample.mp4");
    const auto descriptor = source.descriptor();

    check(descriptor.sourceKind == framecore::SourceKind::RecordedFile,
          "Descriptor identifies a recorded-file source");
    check(descriptor.connectionKind == framecore::ConnectionKind::File,
          "Descriptor identifies file-based connection");
    check(descriptor.sourceId == "videos/sample.mp4",
          "Descriptor preserves the selected file path");
    check(descriptor.backendId == "OpenCV.VideoCapture",
          "Descriptor identifies the capture backend");
    check(!descriptor.identityStable,
          "File path is not reported as a stable physical identity");
}

void testEmptyPath()
{
    recorded::RecordedFrameSource source("");

    check(!source.open(),
          "Opening an empty path fails");

    check(!source.isOpened(),
          "Source remains closed after empty-path failure");
}

void testInvalidPath()
{
    recorded::RecordedFrameSource source(
        "__recorded_test_file_that_does_not_exist__.mp4");

    check(!source.open(),
          "Opening a nonexistent video fails");

    check(!source.isOpened(),
          "Source remains closed after invalid-path failure");
}

void testCloseWhileClosed()
{
    recorded::RecordedFrameSource source("sample.mp4");

    source.close();

    check(!source.isOpened(),
          "Closing an already closed source is safe");
}

} // namespace

int main()
{
    testSourceNameAndPath();
    testDescriptorIdentifiesRecordedFileSource();
    testEmptyPath();
    testInvalidPath();
    testCloseWhileClosed();

    if (failures != 0)
    {
        std::cerr << "\n" << failures
                  << " test(s) failed.\n";
        return 1;
    }

    std::cout << "\nAll RecordedFrameSource tests passed.\n";
    return 0;
}
