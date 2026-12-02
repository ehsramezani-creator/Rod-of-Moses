#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace captureipc
{
inline constexpr std::uint32_t WireMagic = 0x434D4F52U;
inline constexpr std::uint16_t ProtocolMajor = 1;
inline constexpr std::uint16_t ProtocolMinor = 0;
inline constexpr std::size_t WireHeaderSize = 44;
inline constexpr std::size_t FrameDescriptorWireSize = 80;
using SessionNonce = std::array<std::uint8_t, 16>;

enum class MessageType : std::uint16_t {
    Hello=1, HelloAck=2, Open=3, OpenResult=4, Read=5, Frame=6,
    NoFrame=7, Seek=8, SeekResult=9, Pause=10, Resume=11,
    Close=12, Shutdown=13, Status=14, Error=15
};
// Error messages encode this value as a 32-bit little-endian prefix followed by UTF-8 text.
enum class WorkerErrorCode : std::uint32_t {
    BackendNotAvailable = 1,
    InvalidCommand = 2,
    SessionMismatch = 3
};
enum class ProtocolError {
    None, Truncated, BadMagic, UnsupportedVersion, InvalidMessageType,
    InvalidFlags, InvalidRequestId, PayloadTooLarge, SizeMismatch,
    InvalidFrameMetadata
};
struct WireMessage final {
    MessageType type = MessageType::Error;
    std::uint16_t flags = 0;
    std::uint64_t requestId = 0;
    SessionNonce sessionNonce{};
    std::vector<std::byte> payload;
};
enum class PixelFormat : std::uint32_t { Bgr24=1, Bgra32=2, Gray8=3 };
enum class MediaTimestampDomain : std::uint8_t { Unknown=0, MediaTimeline=1 };
struct FrameDescriptor final {
    std::uint32_t width=0, height=0, rowStride=0;
    PixelFormat pixelFormat=PixelFormat::Bgr24;
    std::uint64_t payloadBytes=0, sourceGeneration=0, sequence=0, displayFrameNumber=0;
    std::int64_t capturedQpcTicks=0, qpcFrequency=0, mediaTimestampNanoseconds=0;
    MediaTimestampDomain mediaTimestampDomain=MediaTimestampDomain::Unknown;
};
ProtocolError encodeMessage(const WireMessage&, std::size_t maximumPayloadBytes,
                            std::vector<std::byte>& encoded);
ProtocolError decodeMessage(std::span<const std::byte>, std::size_t maximumPayloadBytes,
                            WireMessage& message);
ProtocolError validateFrameDescriptor(const FrameDescriptor&, std::uint32_t maximumWidth,
                                      std::uint32_t maximumHeight, std::uint64_t maximumFrameBytes);
ProtocolError encodeFrameDescriptor(const FrameDescriptor&, std::vector<std::byte>& encoded);
ProtocolError decodeFrameDescriptor(std::span<const std::byte>, FrameDescriptor& descriptor);
bool isKnownMessageType(MessageType) noexcept;
bool isZeroNonce(const SessionNonce&) noexcept;
} // namespace captureipc
