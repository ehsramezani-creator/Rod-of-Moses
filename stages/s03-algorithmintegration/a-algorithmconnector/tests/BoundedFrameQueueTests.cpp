#include "AlgorithmConnector/BoundedFrameQueue.h"

#include <chrono>
#include <cstdlib>
#include <memory>
#include <stdexcept>

namespace
{

void check(bool condition)
{
    if (!condition)
        std::abort();
}

algorithm_connector::AlgorithmInput makeInput(std::uint64_t sequence)
{
    auto frame = std::make_shared<rod::contracts::s02s03::FrameV1>();
    frame->image = cv::Mat(2, 2, CV_8UC3, cv::Scalar(0, 0, 0));
    frame->pixelFormat = rod::contracts::s02s03::PixelFormatV1::BGR8;
    frame->colorSpace = rod::contracts::s02s03::ColorSpaceV1::BGR;
    frame->sessionId = "BoundedFrameQueueTest";
    frame->sequence = sequence;

    algorithm_connector::AlgorithmInput input;
    input.frame = std::move(frame);
    input.deliveredAt = std::chrono::steady_clock::now();
    return input;
}

void testDefaultCapacityAndBasicFifoOrder()
{
    algorithm_connector::BoundedFrameQueue queue;
    check(queue.capacity() == 3);
    check(queue.size() == 0);

    check(queue.push(makeInput(1), algorithm_connector::AlgorithmQueuePolicy::FIFO)
          == algorithm_connector::QueuePushResult::Enqueued);
    check(queue.push(makeInput(2), algorithm_connector::AlgorithmQueuePolicy::FIFO)
          == algorithm_connector::QueuePushResult::Enqueued);
    check(queue.push(makeInput(3), algorithm_connector::AlgorithmQueuePolicy::FIFO)
          == algorithm_connector::QueuePushResult::Enqueued);
    check(queue.size() == 3);

    algorithm_connector::AlgorithmInput output;
    check(queue.tryPop(output) && output.frame->sequence == 1);
    check(queue.tryPop(output) && output.frame->sequence == 2);
    check(queue.tryPop(output) && output.frame->sequence == 3);
    check(!queue.tryPop(output));
}

void testFifoRejectsIncomingFrameWhenFull()
{
    algorithm_connector::BoundedFrameQueue queue(2);

    check(queue.push(makeInput(10), algorithm_connector::AlgorithmQueuePolicy::FIFO)
          == algorithm_connector::QueuePushResult::Enqueued);
    check(queue.push(makeInput(11), algorithm_connector::AlgorithmQueuePolicy::FIFO)
          == algorithm_connector::QueuePushResult::Enqueued);
    check(queue.push(makeInput(12), algorithm_connector::AlgorithmQueuePolicy::FIFO)
          == algorithm_connector::QueuePushResult::RejectedFull);

    algorithm_connector::AlgorithmInput output;
    check(queue.tryPop(output) && output.frame->sequence == 10);
    check(queue.tryPop(output) && output.frame->sequence == 11);
    check(!queue.tryPop(output));
}

void testLatestReplacesOldestAndPreservesNewestOrder()
{
    algorithm_connector::BoundedFrameQueue queue(3);

    for (std::uint64_t sequence = 1; sequence <= 3; ++sequence)
        check(queue.push(makeInput(sequence), algorithm_connector::AlgorithmQueuePolicy::Latest)
              == algorithm_connector::QueuePushResult::Enqueued);

    check(queue.push(makeInput(4), algorithm_connector::AlgorithmQueuePolicy::Latest)
          == algorithm_connector::QueuePushResult::ReplacedOldest);
    check(queue.push(makeInput(5), algorithm_connector::AlgorithmQueuePolicy::Latest)
          == algorithm_connector::QueuePushResult::ReplacedOldest);

    algorithm_connector::AlgorithmInput output;
    check(queue.tryPop(output) && output.frame->sequence == 3);
    check(queue.tryPop(output) && output.frame->sequence == 4);
    check(queue.tryPop(output) && output.frame->sequence == 5);
    check(!queue.tryPop(output));
}

void testFixedIntervalRejectsWhenFull()
{
    algorithm_connector::BoundedFrameQueue queue(1);

    check(queue.push(makeInput(20), algorithm_connector::AlgorithmQueuePolicy::FixedInterval)
          == algorithm_connector::QueuePushResult::Enqueued);
    check(queue.push(makeInput(21), algorithm_connector::AlgorithmQueuePolicy::FixedInterval)
          == algorithm_connector::QueuePushResult::RejectedFull);

    algorithm_connector::AlgorithmInput output;
    check(queue.tryPop(output) && output.frame->sequence == 20);
}

void testWrapAroundAndCustomCapacity()
{
    algorithm_connector::BoundedFrameQueue queue(2);
    algorithm_connector::AlgorithmInput output;

    check(queue.push(makeInput(30), algorithm_connector::AlgorithmQueuePolicy::FIFO)
          == algorithm_connector::QueuePushResult::Enqueued);
    check(queue.tryPop(output) && output.frame->sequence == 30);

    check(queue.push(makeInput(31), algorithm_connector::AlgorithmQueuePolicy::FIFO)
          == algorithm_connector::QueuePushResult::Enqueued);
    check(queue.push(makeInput(32), algorithm_connector::AlgorithmQueuePolicy::FIFO)
          == algorithm_connector::QueuePushResult::Enqueued);
    check(queue.tryPop(output) && output.frame->sequence == 31);
    check(queue.tryPop(output) && output.frame->sequence == 32);
}

void testCloseDrainsPendingItemsAndRejectsNewInput()
{
    algorithm_connector::BoundedFrameQueue queue(2);
    check(queue.push(makeInput(40), algorithm_connector::AlgorithmQueuePolicy::FIFO)
          == algorithm_connector::QueuePushResult::Enqueued);

    queue.close();
    check(queue.isClosed());
    check(queue.push(makeInput(41), algorithm_connector::AlgorithmQueuePolicy::FIFO)
          == algorithm_connector::QueuePushResult::Closed);

    algorithm_connector::AlgorithmInput output;
    check(queue.waitPop(std::stop_token{}, output));
    check(output.frame->sequence == 40);
    check(!queue.waitPop(std::stop_token{}, output));
}

void testClearDiscardsPendingItemsAndQueueRemainsUsable()
{
    algorithm_connector::BoundedFrameQueue queue(3);
    check(queue.push(makeInput(70), algorithm_connector::AlgorithmQueuePolicy::FIFO)
          == algorithm_connector::QueuePushResult::Enqueued);
    check(queue.push(makeInput(71), algorithm_connector::AlgorithmQueuePolicy::FIFO)
          == algorithm_connector::QueuePushResult::Enqueued);
    check(queue.clear() == 2);
    check(queue.size() == 0);
    check(!queue.isClosed());
    check(queue.push(makeInput(72), algorithm_connector::AlgorithmQueuePolicy::FIFO)
          == algorithm_connector::QueuePushResult::Enqueued);
    algorithm_connector::AlgorithmInput output;
    check(queue.tryPop(output) && output.frame->sequence == 72);
    check(!queue.tryPop(output));
}


void testHighWaterMarkTracksPeakDepth()
{
    algorithm_connector::BoundedFrameQueue queue(2);
    check(queue.highWaterMark() == 0);

    check(queue.push(makeInput(80), algorithm_connector::AlgorithmQueuePolicy::FIFO)
          == algorithm_connector::QueuePushResult::Enqueued);
    check(queue.push(makeInput(81), algorithm_connector::AlgorithmQueuePolicy::FIFO)
          == algorithm_connector::QueuePushResult::Enqueued);
    check(queue.highWaterMark() == 2);

    algorithm_connector::AlgorithmInput output;
    check(queue.tryPop(output));
    check(queue.push(makeInput(82), algorithm_connector::AlgorithmQueuePolicy::Latest)
          == algorithm_connector::QueuePushResult::Enqueued);
    check(queue.highWaterMark() == 2);

    queue.clear();
    check(queue.highWaterMark() == 2);
}
void testZeroCapacityIsRejected()
{
    bool threw = false;
    try
    {
        algorithm_connector::BoundedFrameQueue queue(0);
    }
    catch (const std::invalid_argument&)
    {
        threw = true;
    }
    check(threw);
}

} // namespace

int main()
{
    testDefaultCapacityAndBasicFifoOrder();
    testFifoRejectsIncomingFrameWhenFull();
    testLatestReplacesOldestAndPreservesNewestOrder();
    testFixedIntervalRejectsWhenFull();
    testWrapAroundAndCustomCapacity();
    testCloseDrainsPendingItemsAndRejectsNewInput();
    testClearDiscardsPendingItemsAndQueueRemainsUsable();
    testHighWaterMarkTracksPeakDepth();
    testZeroCapacityIsRejected();
    return 0;
}
