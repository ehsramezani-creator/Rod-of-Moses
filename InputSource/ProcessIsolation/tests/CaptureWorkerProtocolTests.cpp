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
 bad=wire;bad[6]=std::byte{2};check(captureipc::decodeMessage(bad,8,out)==captureipc::ProtocolError::UnsupportedVersion,"mismatched minor version rejected");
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

void diagnosticsSnapshotRoundTripAndBounds(){
 framecore::diagnostics::Snapshot in;in.nextCursor=2;in.droppedRecordCount=3;in.complete=false;in.recordCount=1;
 auto&r=in.records[0];r.cursor=2;r.operationId=7;r.requestId=11;r.sourceGeneration=4;r.startTicks=100;r.endTicks=180;r.qpcFrequency=10000000;
 r.backend=framecore::diagnostics::Backend::MediaFoundationSourceReader;r.operation=framecore::diagnostics::Operation::Flush;
 r.stage=framecore::diagnostics::Stage::FlushCall;r.outcome=framecore::diagnostics::Outcome::Completed;r.cancellation=framecore::diagnostics::Cancellation::NotRequested;r.nativeStatus=0;r.clockDomain=1;
 in.aggregates[static_cast<std::size_t>(r.operation)].count=1;in.aggregates[static_cast<std::size_t>(r.operation)].maximumDurationTicks=80;
 in.stageAggregates[static_cast<std::size_t>(r.stage)].count=1;in.stageAggregates[static_cast<std::size_t>(r.stage)].maximumDurationTicks=80;
 std::vector<std::byte> wire;check(captureipc::encodeDiagnosticsSnapshot(in,wire)==captureipc::ProtocolError::None,"diagnostics snapshot encodes");
 framecore::diagnostics::Snapshot out;check(captureipc::decodeDiagnosticsSnapshot(wire,out)==captureipc::ProtocolError::None,"diagnostics snapshot decodes");
 check(out.nextCursor==2&&out.droppedRecordCount==3&&!out.complete&&out.recordCount==1,"snapshot envelope round-trips");
 // Historical drops do not make a newer incremental cursor interval incomplete.
 auto incremental=in;incremental.complete=true;std::vector<std::byte>incrementalWire;
 check(captureipc::encodeDiagnosticsSnapshot(incremental,incrementalWire)==captureipc::ProtocolError::None,"complete incremental snapshot permits cumulative historical drops");
 framecore::diagnostics::Snapshot incrementalDecoded;
 check(captureipc::decodeDiagnosticsSnapshot(incrementalWire,incrementalDecoded)==captureipc::ProtocolError::None&&incrementalDecoded.complete&&incrementalDecoded.droppedRecordCount==3,"incremental completeness and cumulative drop count round-trip independently");
 check(out.records[0].operation==r.operation&&out.records[0].stage==r.stage&&out.records[0].endTicks==180,"snapshot record round-trips");
 check(out.stageAggregates[static_cast<std::size_t>(r.stage)].count==1&&out.stageAggregates[static_cast<std::size_t>(r.stage)].maximumDurationTicks==80,"stage aggregates round-trip");
 check(out.aggregates[static_cast<std::size_t>(r.operation)].count==1&&out.aggregates[static_cast<std::size_t>(r.operation)].maximumDurationTicks==80,"operation aggregates round-trip");
 auto bad=wire;bad.back()=std::byte{1};check(captureipc::decodeDiagnosticsSnapshot(bad,out)==captureipc::ProtocolError::InvalidFrameMetadata,"nonzero reserved bytes rejected");
 bad=wire;bad.resize(10);check(captureipc::decodeDiagnosticsSnapshot(bad,out)==captureipc::ProtocolError::PayloadTooLarge,"truncated snapshot rejected");
}
void handshakeDescriptorIsStrict(){
 captureipc::HandshakeDescriptor in;in.flags=1;std::vector<std::byte> wire;
 check(captureipc::encodeHandshakeDescriptor(in,wire)==captureipc::ProtocolError::None,"handshake descriptor encodes");
 captureipc::HandshakeDescriptor out;check(captureipc::decodeHandshakeDescriptor(wire,out)==captureipc::ProtocolError::None,"handshake descriptor decodes");
 check(out.diagnosticsSchemaVersion==in.diagnosticsSchemaVersion&&out.maximumSnapshotBytes==in.maximumSnapshotBytes&&out.flags==1,"handshake capability fields round-trip");
 in.flags=2;check(captureipc::encodeHandshakeDescriptor(in,wire)==captureipc::ProtocolError::InvalidSourceConfiguration,"unknown handshake flags rejected");
}
void sourceConfigurationSchemaThreeRoundTrips(){
 captureipc::SourceConfiguration decoded;std::vector<std::byte>wire;
 captureipc::SourceConfiguration recorded;recorded.type=captureipc::WorkerSourceType::RecordedFile;recorded.filePathUtf8="fixture.avi";recorded.rangeStartNanoseconds=1000000;recorded.rangeEndNanoseconds=9000000;
 check(captureipc::encodeSourceConfiguration(recorded,wire)==captureipc::ProtocolError::None,"Recorded schema-v3 config encodes");
 check(captureipc::decodeSourceConfiguration(wire,decoded)==captureipc::ProtocolError::None,"Recorded schema-v3 config decodes");
 check(decoded.type==recorded.type&&decoded.filePathUtf8==recorded.filePathUtf8&&decoded.rangeStartNanoseconds==recorded.rangeStartNanoseconds&&decoded.rangeEndNanoseconds==recorded.rangeEndNanoseconds,"Recorded path/range round-trip");
 captureipc::SourceConfiguration webcam;webcam.type=captureipc::WorkerSourceType::WebcamDevice;webcam.webcamSymbolicLinkUtf8="mf-device-symbolic-link";webcam.cameraBackend=1400;
 check(captureipc::encodeSourceConfiguration(webcam,wire)==captureipc::ProtocolError::None,"stable Webcam symbolic-link config encodes");
 check(captureipc::decodeSourceConfiguration(wire,decoded)==captureipc::ProtocolError::None&&decoded.webcamSymbolicLinkUtf8==webcam.webcamSymbolicLinkUtf8,"Webcam symbolic link round-trips");
 webcam.webcamSymbolicLinkUtf8.clear();webcam.cameraIndex=3;
 check(captureipc::encodeSourceConfiguration(webcam,wire)==captureipc::ProtocolError::None,"explicit unstable Webcam index config encodes");
 captureipc::SourceConfiguration direct;direct.type=captureipc::WorkerSourceType::DirectWindow;direct.windowHandle=0x1234;direct.targetProcessId=42;direct.processCreationTime=987654;direct.windowClassUtf8="TestWindowClass";
 check(captureipc::encodeSourceConfiguration(direct,wire)==captureipc::ProtocolError::None,"Direct identity config encodes");
 check(captureipc::decodeSourceConfiguration(wire,decoded)==captureipc::ProtocolError::None&&decoded.windowHandle==direct.windowHandle&&decoded.targetProcessId==42&&decoded.processCreationTime==987654&&decoded.windowClassUtf8==direct.windowClassUtf8,"Direct identity round-trips");
 direct.targetProcessId=0;check(captureipc::encodeSourceConfiguration(direct,wire)==captureipc::ProtocolError::InvalidSourceConfiguration,"Direct identity without PID rejected");
 recorded.filePathUtf8=std::string("bad") + char(0) + "path";check(captureipc::encodeSourceConfiguration(recorded,wire)==captureipc::ProtocolError::InvalidSourceConfiguration,"embedded NUL rejected");
 recorded.filePathUtf8="fixture.avi";recorded.rangeEndNanoseconds=recorded.rangeStartNanoseconds;check(captureipc::encodeSourceConfiguration(recorded,wire)==captureipc::ProtocolError::InvalidSourceConfiguration,"invalid Recorded range rejected");
 recorded.rangeEndNanoseconds=0;recorded.filePathUtf8.assign(captureipc::MaximumSourcePathBytes+1,'x');check(captureipc::encodeSourceConfiguration(recorded,wire)==captureipc::ProtocolError::InvalidSourceConfiguration,"oversized Recorded path rejected");
 captureipc::SourceMetadata live{0,0,0,0,0,7},live2;check(captureipc::encodeSourceMetadata(live,wire)==captureipc::ProtocolError::None,"live metadata permits unknown dimensions and timing");
 check(captureipc::decodeSourceMetadata(wire,live2)==captureipc::ProtocolError::None&&live2.sourceGeneration==7&&live2.frameCount==0,"live metadata round-trips unknown values");
 captureipc::SourceMetadata malformed{640,0,0,0,0,7};check(captureipc::encodeSourceMetadata(malformed,wire)==captureipc::ProtocolError::InvalidFrameMetadata,"half-known dimensions rejected");
 captureipc::SourceMetadata m{640,480,120,30000000,4000000000ULL,8},m2;check(captureipc::encodeSourceMetadata(m,wire)==captureipc::ProtocolError::None,"Recorded metadata encodes");
 check(captureipc::decodeSourceMetadata(wire,m2)==captureipc::ProtocolError::None&&m2.sourceGeneration==8&&m2.frameCount==120,"Recorded metadata round-trips");
 captureipc::SeekRequest seek{5000000,1000000,9000000},seek2;check(captureipc::encodeSeekRequest(seek,wire)==captureipc::ProtocolError::None,"seek request encodes");
 check(captureipc::decodeSeekRequest(wire,seek2)==captureipc::ProtocolError::None&&seek2.targetNanoseconds==seek.targetNanoseconds,"seek request round-trips");
 seek.targetNanoseconds=seek.rangeEndNanoseconds;check(captureipc::encodeSeekRequest(seek,wire)==captureipc::ProtocolError::InvalidSourceConfiguration,"exclusive range end is rejected as a seek target");
}
}
int main(){messageRoundTrip();rejectMalformedMessages();diagnosticsSnapshotRoundTripAndBounds();handshakeDescriptorIsStrict();frameRoundTripAndBounds();rejectBadDescriptorEncoding();sourceConfigurationSchemaThreeRoundTrips();
 std::cout<<"All CaptureWorkerProtocol tests passed.\n";return EXIT_SUCCESS;}
