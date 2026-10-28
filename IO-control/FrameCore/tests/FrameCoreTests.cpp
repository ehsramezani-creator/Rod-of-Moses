#include "FrameManager.h"
#include "FramePipeline.h"

#include <opencv2/core.hpp>

#include <cassert>
#include <chrono>
#include <iostream>
#include <stdexcept>
#include <utility>

using namespace framecore;

namespace
{

void testBgrFrameKeepsConfiguredSize()
{
    FrameManager::Config config;
    config.targetSize = cv::Size(320, 180);
    FrameManager manager(config);

    RawFrame input;
    input.image = cv::Mat(100, 200, CV_8UC3, cv::Scalar(10, 20, 30));

    const auto output = manager.process(input, "test", 7);

    assert(output.isValid());
    assert(output.image.cols == 320);
    assert(output.image.rows == 180);
    assert(output.image.type() == CV_8UC3);
    assert(output.sequence == 7);
    assert(output.sourceName == "test");
}

void testFrameManagerOwnsIndependentImageData()
{
    FrameManager::Config config;
    config.targetSize = cv::Size(80, 60);
    FrameManager manager(config);

    RawFrame input;
    input.image = cv::Mat(60, 80, CV_8UC3, cv::Scalar(10, 20, 30));

    const auto output = manager.process(input, "ownership-test", 1);

    input.image.setTo(cv::Scalar(90, 80, 70));

    const cv::Vec3b pixel = output.image.at<cv::Vec3b>(0, 0);
    assert(pixel[0] == 10);
    assert(pixel[1] == 20);
    assert(pixel[2] == 30);
}

void testGrayFrameConvertsToBgr()
{
    FrameManager::Config config;
    config.targetSize = cv::Size(80, 60);
    FrameManager manager(config);

    RawFrame input;
    input.image = cv::Mat(60, 80, CV_8UC1, cv::Scalar(127));

    const auto output = manager.process(input, "gray-test", 1);

    assert(output.image.type() == CV_8UC3);
    const cv::Vec3b pixel = output.image.at<cv::Vec3b>(30, 40);
    assert(pixel[0] == 127 && pixel[1] == 127 && pixel[2] == 127);
}

void testPipelineDropsOldestFrameWhenFull()
{
    FramePipeline pipeline(2);

    for (std::uint64_t sequence = 1; sequence <= 3; ++sequence)
    {
        StandardFrame frame;
        frame.image = cv::Mat(4, 4, CV_8UC3, cv::Scalar(0, 0, 0));
        frame.sourceName = "unit-test";
        frame.sequence = sequence;
        frame.capturedAt = std::chrono::steady_clock::now();
        frame.standardizedAt = frame.capturedAt;
        assert(pipeline.push(std::move(frame)));
    }

    const auto stats = pipeline.stats();
    assert(stats.queued == 2);
    assert(stats.droppedOldest == 1);

    StandardFrame first;
    StandardFrame second;
    assert(pipeline.tryPop(first));
    assert(pipeline.tryPop(second));
    assert(first.sequence == 2);
    assert(second.sequence == 3);
}

void testPipelinePoppedFrameSurvivesOtherFrameMutation()
{
    FramePipeline pipeline(2);

    StandardFrame original;
    original.image = cv::Mat(4, 4, CV_8UC3, cv::Scalar(10, 20, 30));
    original.sourceName = "ownership-test";
    original.sequence = 1;
    original.capturedAt = std::chrono::steady_clock::now();
    original.standardizedAt = original.capturedAt;

    assert(pipeline.push(original));

    StandardFrame popped;
    assert(pipeline.tryPop(popped));

    // Deliberately share the popped frame's image storage.
    StandardFrame alias = popped;
    alias.image.setTo(cv::Scalar(90, 80, 70));

    // This assertion documents whether a shallow StandardFrame copy can
    // mutate another frame that references the same OpenCV allocation.
    const cv::Vec3b pixel = popped.image.at<cv::Vec3b>(0, 0);
    assert(pixel[0] == 10);
    assert(pixel[1] == 20);
    assert(pixel[2] == 30);
}

void testEmptyInputIsRejected()
{
    FrameManager manager;
    RawFrame input;

    bool threw = false;
    try
    {
        (void)manager.process(input, "test", 1);
    }
    catch (const std::invalid_argument&)
    {
        threw = true;
    }

    assert(threw);
}

} // namespace

int main()
{
    testBgrFrameKeepsConfiguredSize();
    testFrameManagerOwnsIndependentImageData();
    testGrayFrameConvertsToBgr();
    testPipelineDropsOldestFrameWhenFull();
    testPipelinePoppedFrameSurvivesOtherFrameMutation();
    testEmptyInputIsRejected();

    std::cout << "All FrameCore tests passed.\n";
    return 0;
}
