#include "CaptureWorkerProtocol.h"
#include <cstdlib>
#include <iostream>
#include <limits>
#include <vector>
namespace {
void check(bool ok,const char* why){if(!ok){std::cerr<<"FAILED: "<<why<<'\n';std::exit(EXIT_FAILURE);}}
captureipc::SessionNonce nonce(){captureipc::SessionNonce n{};n[0]=0xA5;n[7]=0x5A;n[15]=0xC3;return n;}
void messageRoundTrip(){
 captureipc::WireMessage in;in.type=captureipc::MessageType::Read;in.requestId=42;in.sessionNonce=nonce();
 in.payload={std::byte{1},std::byte{2},std::byte{0xFE}};
 std::vector<std::byte> wire;
 check(captureipc::encodeMessage(in,16,wire)==captureipc::ProtocolError::None,"message encodes");
 check(wire.size()==captureipc::WireHeaderSize+in.payload.size(),"header size is fixed");
 captureipc::WireMessage out;
 check(captureipc::decodeMessage(wire,16,out)==captureipc::ProtocolError::None,"message decodes");
 check(out.type==in.type&&out.requestId==in.requestId&&out.sessionNonce==in.sessionNonce&&out.payload==in.payload,
       "message fields round-trip");
}
void rejectMalformedMessages(){
 captureipc::WireMessage in;in.type=captureipc::MessageType::Hello;in.requestId=1;in.sessionNonce=nonce();in.payload={std::byte{0xAA}};
 std::vector<std::byte> wire;check(captureipc::encodeMessage(in,8,wire)==captureipc::ProtocolError::None,"baseline encodes");
 auto bad=wire;captureipc::WireMessage out;
 bad.resize(12);check(captureipc::decodeMessage(bad,8,out)==captureipc::ProtocolError::Truncated,"partial header rejected");
 bad=wire;bad[0]=std::byte{0};check(captureipc::decodeMessage(bad,8,out)==captureipc::ProtocolError::BadMagic,"bad magic rejected");
 bad=wire;bad[4]=std::byte{2};check(captureipc::decodeMessage(bad,8,out)==captureipc::ProtocolError::UnsupportedVersion,"unsupported major version rejected");
 bad=wire;bad[8]=std::byte{0xFF};check(captureipc::decodeMessage(bad,8,out)==captureipc::ProtocolError::InvalidMessageType,"unknown message type rejected");
 bad=wire;bad.pop_back();check(captureipc::decodeMessage(bad,8,out)==captureipc::ProtocolError::SizeMismatch,"truncated payload rejected");
 bad=wire;bad[36]=std::byte{9};check(captureipc::decodeMessage(bad,8,out)==captureipc::ProtocolError::PayloadTooLarge,"oversized payload rejected");
 bad=wire;bad[12]=std::byte{0};for(std::size_t i=13;i<20;++i)bad[i]=std::byte{0};
 check(captureipc::decodeMessage(bad,8,out)==captureipc::ProtocolError::InvalidRequestId,"zero wire request ID rejected");
 bad=wire;for(std::size_t i=20;i<36;++i)bad[i]=std::byte{0};
 check(captureipc::decodeMessage(bad,8,out)==captureipc::ProtocolError::InvalidRequestId,"zero wire nonce rejected");
 in.flags=1;check(captureipc::encodeMessage(in,8,wire)==captureipc::ProtocolError::InvalidFlags,"unknown flags rejected");
 in.flags=0;in.requestId=0;check(captureipc::encodeMessage(in,8,wire)==captureipc::ProtocolError::InvalidRequestId,"zero request id rejected");
 in.requestId=1;in.sessionNonce={};check(captureipc::encodeMessage(in,8,wire)==captureipc::ProtocolError::InvalidRequestId,"zero nonce rejected");
}
captureipc::FrameDescriptor frame(){
 captureipc::FrameDescriptor d;d.width=640;d.height=480;d.rowStride=1920;
 d.pixelFormat=captureipc::PixelFormat::Bgr24;d.payloadBytes=static_cast<std::uint64_t>(d.rowStride)*d.height;
 d.sourceGeneration=9;d.sequence=17;d.displayFrameNumber=21;d.capturedQpcTicks=123456;d.qpcFrequency=10000000;
 return d;
}
void frameRoundTripAndBounds(){
 auto in=frame();check(captureipc::validateFrameDescriptor(in,1920,1080,16U*1024U*1024U)==captureipc::ProtocolError::None,
 "valid BGR frame passes limits");
 std::vector<std::byte> wire;check(captureipc::encodeFrameDescriptor(in,wire)==captureipc::ProtocolError::None,"frame encodes");
 check(wire.size()==captureipc::FrameDescriptorWireSize,"frame descriptor fixed size");
 captureipc::FrameDescriptor out;check(captureipc::decodeFrameDescriptor(wire,out)==captureipc::ProtocolError::None,"frame decodes");
 check(out.width==in.width&&out.height==in.height&&out.rowStride==in.rowStride&&out.payloadBytes==in.payloadBytes,
 "frame dimensions round-trip");
 check(out.sequence==in.sequence&&out.sourceGeneration==in.sourceGeneration,"sequence/generation round-trip");
 check(out.capturedQpcTicks==in.capturedQpcTicks&&out.qpcFrequency==in.qpcFrequency,"QPC fields round-trip");
 check(captureipc::validateFrameDescriptor(in,320,1080,1ULL<<24)==captureipc::ProtocolError::InvalidFrameMetadata,
 "width limit enforced");
 check(captureipc::validateFrameDescriptor(in,1920,1080,1024)==captureipc::ProtocolError::InvalidFrameMetadata,
 "frame byte limit enforced");
 auto bad=in;bad.rowStride=1;check(captureipc::validateFrameDescriptor(bad,1920,1080,1ULL<<24)==captureipc::ProtocolError::InvalidFrameMetadata,
 "short stride rejected");
 bad=in;bad.rowStride=std::numeric_limits<std::uint32_t>::max();bad.height=std::numeric_limits<std::uint32_t>::max();
 bad.payloadBytes=std::numeric_limits<std::uint64_t>::max();
 check(captureipc::validateFrameDescriptor(bad,std::numeric_limits<std::uint32_t>::max(),std::numeric_limits<std::uint32_t>::max(),std::numeric_limits<std::uint64_t>::max())==captureipc::ProtocolError::InvalidFrameMetadata,
 "extreme dimensions with inconsistent payload are rejected");
}
void rejectBadDescriptorEncoding(){
 auto d=frame();std::vector<std::byte> wire;
 check(captureipc::encodeFrameDescriptor(d,wire)==captureipc::ProtocolError::None,"descriptor encodes");
 wire.back()=std::byte{1};captureipc::FrameDescriptor out;
 check(captureipc::decodeFrameDescriptor(wire,out)==captureipc::ProtocolError::InvalidFrameMetadata,
 "reserved bytes must be zero");
 d.pixelFormat=static_cast<captureipc::PixelFormat>(99);
 check(captureipc::validateFrameDescriptor(d,1920,1080,1ULL<<24)==captureipc::ProtocolError::InvalidFrameMetadata,
 "unknown pixel format rejected");
}
void sourceMetadataAndSeekRoundTrip(){
 captureipc::SourceConfiguration c;c.filePathUtf8="fixture.avi";c.rangeStartNanoseconds=1000000;c.rangeEndNanoseconds=9000000;
 std::vector<std::byte> wire;check(captureipc::encodeSourceConfiguration(c,wire)==captureipc::ProtocolError::None,"range-aware source config encodes");
 captureipc::SourceConfiguration decoded;check(captureipc::decodeSourceConfiguration(wire,decoded)==captureipc::ProtocolError::None,"range-aware source config decodes");
 check(decoded.filePathUtf8==c.filePathUtf8&&decoded.rangeStartNanoseconds==c.rangeStartNanoseconds&&decoded.rangeEndNanoseconds==c.rangeEndNanoseconds,"source path and range round-trip");
 captureipc::SourceMetadata m{640,480,120,30000000,4000000000ULL,7},m2;check(captureipc::encodeSourceMetadata(m,wire)==captureipc::ProtocolError::None,"source metadata encodes");
 check(captureipc::decodeSourceMetadata(wire,m2)==captureipc::ProtocolError::None&&m2.sourceGeneration==7&&m2.frameCount==120,"source metadata round-trips");
 captureipc::SeekRequest seek{5000000,1000000,9000000},seek2;check(captureipc::encodeSeekRequest(seek,wire)==captureipc::ProtocolError::None,"seek request encodes");
 check(captureipc::decodeSeekRequest(wire,seek2)==captureipc::ProtocolError::None&&seek2.targetNanoseconds==seek.targetNanoseconds,"seek request round-trips");
 seek.targetNanoseconds=seek.rangeEndNanoseconds;check(captureipc::encodeSeekRequest(seek,wire)==captureipc::ProtocolError::InvalidSourceConfiguration,"exclusive range end is rejected as a seek target");
}
}
int main(){messageRoundTrip();rejectMalformedMessages();frameRoundTripAndBounds();rejectBadDescriptorEncoding();sourceMetadataAndSeekRoundTrip();
 std::cout<<"All CaptureWorkerProtocol tests passed.\n";return EXIT_SUCCESS;}
