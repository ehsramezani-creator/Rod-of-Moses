# FrameCore

A source-independent frame contract and processing layer for Rod-of-Moses.

## Standard frame contract

- OpenCV `cv::Mat`
- 8-bit, three-channel BGR (`CV_8UC3`)
- Default output dimensions: 1280 x 720
- Aspect ratio preserved by default using centered padding
- Capture timestamp, standardization timestamp, source name, and sequence number
- Bounded, thread-safe queue that drops the oldest frame when full

## Components

- `IFrameSource`: interface implemented by each capture module.
- `FrameManager`: converts grayscale/BGRA/BGR 8-bit input to standardized BGR dimensions.
- `FramePipeline`: transfers standardized frames safely between capture and processing threads.

The Direct and recorded-video input sources must convert their image into a valid `cv::Mat` before passing it through this interface. The webcam module can wrap its existing `WebcamCapture::read(cv::Mat&)` method.
