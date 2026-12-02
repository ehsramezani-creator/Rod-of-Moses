#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>
namespace captureipc {
inline constexpr std::uint32_t WireMagic=0x434D4F52U;
inline constexpr std::uint16_t ProtocolMajor=1, ProtocolMinor=1;
inline constexpr std::size_t WireHeaderSize=44, FrameDescriptorWireSize=80;
inline constexpr std::size_t MaximumSourcePathBytes=32768;
inline constexpr std::size_t SourceMetadataWireSize=40;
inline constexpr std::size_t SeekRequestWireSize=24;
using SessionNonce=std::array<std::uint8_t,16>;
enum class MessageType:std::uint16_t { Hello=1,HelloAck=2,Open=3,OpenResult=4,Read=5,Frame=6,NoFrame=7,Seek=8,SeekResult=9,Pause=10,Resume=11,Close=12,Shutdown=13,Status=14,Error=15 };
enum class WorkerErrorCode:std::uint32_t { BackendNotAvailable=1,InvalidCommand=2,SessionMismatch=3,InvalidSourceConfiguration=4,SourceOpenFailed=5,SourceReadFailed=6,InvalidFrame=7 };
enum class ProtocolError { None,Truncated,BadMagic,UnsupportedVersion,InvalidMessageType,InvalidFlags,InvalidRequestId,PayloadTooLarge,SizeMismatch,InvalidFrameMetadata,InvalidSourceConfiguration };
struct WireMessage final { MessageType type=MessageType::Error; std::uint16_t flags=0; std::uint64_t requestId=0; SessionNonce sessionNonce{}; std::vector<std::byte> payload; };
enum class PixelFormat:std::uint32_t { Bgr24=1,Bgra32=2,Gray8=3 };
enum class MediaTimestampDomain:std::uint8_t { Unknown=0,MediaTimeline=1 };
struct FrameDescriptor final { std::uint32_t width=0,height=0,rowStride=0; PixelFormat pixelFormat=PixelFormat::Bgr24; std::uint64_t payloadBytes=0,sourceGeneration=0,sequence=0,displayFrameNumber=0; std::int64_t capturedQpcTicks=0,qpcFrequency=0,mediaTimestampNanoseconds=0; MediaTimestampDomain mediaTimestampDomain=MediaTimestampDomain::Unknown; };
enum class WorkerSourceType:std::uint16_t { RecordedFile=1 };
struct SourceConfiguration final { WorkerSourceType type=WorkerSourceType::RecordedFile; std::string filePathUtf8; std::uint64_t rangeStartNanoseconds=0; std::uint64_t rangeEndNanoseconds=0; };
struct SourceMetadata final { std::uint32_t width=0,height=0; std::uint64_t frameCount=0,fpsMicro=0,durationNanoseconds=0,sourceGeneration=0; };
struct SeekRequest final { std::uint64_t targetNanoseconds=0,rangeStartNanoseconds=0,rangeEndNanoseconds=0; };
ProtocolError encodeMessage(const WireMessage&,std::size_t,std::vector<std::byte>&);
ProtocolError decodeMessage(std::span<const std::byte>,std::size_t,WireMessage&);
ProtocolError validateFrameDescriptor(const FrameDescriptor&,std::uint32_t,std::uint32_t,std::uint64_t);
ProtocolError encodeFrameDescriptor(const FrameDescriptor&,std::vector<std::byte>&);
ProtocolError decodeFrameDescriptor(std::span<const std::byte>,FrameDescriptor&);
ProtocolError encodeSourceConfiguration(const SourceConfiguration&,std::vector<std::byte>&);
ProtocolError decodeSourceConfiguration(std::span<const std::byte>,SourceConfiguration&);
ProtocolError encodeSourceMetadata(const SourceMetadata&,std::vector<std::byte>&);
ProtocolError decodeSourceMetadata(std::span<const std::byte>,SourceMetadata&);
ProtocolError encodeSeekRequest(const SeekRequest&,std::vector<std::byte>&);
ProtocolError decodeSeekRequest(std::span<const std::byte>,SeekRequest&);
bool isKnownMessageType(MessageType) noexcept;
bool isZeroNonce(const SessionNonce&) noexcept;
} // namespace captureipc
