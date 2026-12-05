#include "WindowsNamedPipe.h"
#include "CaptureWorkerSourceFactory.h"
#include "RecordedFrameSource.h"
#include "WebcamFrameSource.h"
#ifdef _WIN32
#include "DirectFrameSource.h"
#include <Windows.h>
#include <winrt/base.h>
#include <opencv2/core.hpp>
#include <opencv2/imgproc.hpp>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cwchar>
#include <iostream>
#include <limits>
#include <memory>
#include <string>
#include <vector>
#include <utility>
namespace {
constexpr std::size_t ControlMax=64U*1024U;
constexpr std::uint32_t MaxWidth=8192,MaxHeight=8192;
constexpr std::uint64_t MaxFrameBytes=256ULL*1024ULL*1024ULL;
constexpr std::size_t FramePayloadMax=static_cast<std::size_t>(MaxFrameBytes)+captureipc::FrameDescriptorWireSize;
constexpr auto IoDeadline=std::chrono::seconds(10);
void append32(std::vector<std::byte>&p,std::uint32_t v){for(unsigned i=0;i<4;++i)p.push_back(static_cast<std::byte>((v>>(i*8U))&0xFFU));}
bool sendResponse(captureipc::WindowsNamedPipe&pipe,const captureipc::WireMessage&req,captureipc::MessageType type,std::vector<std::byte>payload,std::size_t max,std::string&err){captureipc::WireMessage r;r.type=type;r.requestId=req.requestId;r.sessionNonce=req.sessionNonce;r.payload=std::move(payload);return pipe.send(r,max,IoDeadline,err);}
bool sendError(captureipc::WindowsNamedPipe&pipe,const captureipc::WireMessage&req,captureipc::WorkerErrorCode code,const char*message,std::string&err){std::vector<std::byte>p;append32(p,static_cast<std::uint32_t>(code));for(unsigned char c:std::string(message))p.push_back(static_cast<std::byte>(c));return sendResponse(pipe,req,captureipc::MessageType::Error,std::move(p),ControlMax,err);}
bool sendFrame(captureipc::WindowsNamedPipe&pipe,const captureipc::WireMessage&req,const framecore::RawFrame&f,std::uint64_t sequence,std::uint64_t generation,std::uint64_t displayFrameNumber,std::string&err){
 if(f.image.empty()||f.image.cols<=0||f.image.rows<=0||f.image.cols>static_cast<int>(MaxWidth)||f.image.rows>static_cast<int>(MaxHeight))return sendError(pipe,req,captureipc::WorkerErrorCode::InvalidFrame,"Capture backend returned an unsupported frame shape.",err);
 cv::Mat bgr;try{if(f.image.type()==CV_8UC3)bgr=f.image;else if(f.image.type()==CV_8UC4)cv::cvtColor(f.image,bgr,cv::COLOR_BGRA2BGR);else if(f.image.type()==CV_8UC1)cv::cvtColor(f.image,bgr,cv::COLOR_GRAY2BGR);else return sendError(pipe,req,captureipc::WorkerErrorCode::InvalidFrame,"Capture backend returned an unsupported pixel format.",err);}catch(...){return sendError(pipe,req,captureipc::WorkerErrorCode::InvalidFrame,"Capture frame conversion failed.",err);}
 if(bgr.empty()||bgr.cols>static_cast<int>(MaxWidth)||bgr.rows>static_cast<int>(MaxHeight))return sendError(pipe,req,captureipc::WorkerErrorCode::InvalidFrame,"Normalized frame dimensions exceed IPC bounds.",err);
 const auto w=static_cast<std::uint32_t>(bgr.cols),h=static_cast<std::uint32_t>(bgr.rows);const std::uint64_t stride=static_cast<std::uint64_t>(w)*3,bytes=stride*h;
 if(stride>std::numeric_limits<std::uint32_t>::max()||!bytes||bytes>MaxFrameBytes)return sendError(pipe,req,captureipc::WorkerErrorCode::InvalidFrame,"Capture frame exceeds configured IPC bounds.",err);
 LARGE_INTEGER ticks{},freq{};if(!QueryPerformanceCounter(&ticks)||!QueryPerformanceFrequency(&freq)||ticks.QuadPart<0||freq.QuadPart<=0)return sendError(pipe,req,captureipc::WorkerErrorCode::InvalidFrame,"Worker monotonic clock query failed.",err);
 captureipc::FrameDescriptor d;d.width=w;d.height=h;d.rowStride=static_cast<std::uint32_t>(stride);d.pixelFormat=captureipc::PixelFormat::Bgr24;d.payloadBytes=bytes;d.sourceGeneration=generation;d.sequence=sequence;d.displayFrameNumber=displayFrameNumber;d.capturedQpcTicks=ticks.QuadPart;d.qpcFrequency=freq.QuadPart;
 if(f.mediaTimestamp&&f.mediaTimestamp->isValid()){if(f.mediaTimestamp->value.count()<0)return sendError(pipe,req,captureipc::WorkerErrorCode::InvalidFrame,"Negative media timestamp rejected.",err);d.mediaTimestampNanoseconds=f.mediaTimestamp->value.count();d.mediaTimestampDomain=captureipc::MediaTimestampDomain::MediaTimeline;}
 if(captureipc::validateFrameDescriptor(d,MaxWidth,MaxHeight,MaxFrameBytes)!=captureipc::ProtocolError::None)return sendError(pipe,req,captureipc::WorkerErrorCode::InvalidFrame,"Frame descriptor failed protocol validation.",err);
 std::vector<std::byte>p;if(captureipc::encodeFrameDescriptor(d,p)!=captureipc::ProtocolError::None)return sendError(pipe,req,captureipc::WorkerErrorCode::InvalidFrame,"Frame descriptor encoding failed.",err);
 p.reserve(captureipc::FrameDescriptorWireSize+static_cast<std::size_t>(bytes));for(int y=0;y<bgr.rows;++y){const auto*row=bgr.ptr<std::uint8_t>(y);for(std::uint64_t x=0;x<stride;++x)p.push_back(static_cast<std::byte>(row[x]));}
 return sendResponse(pipe,req,captureipc::MessageType::Frame,std::move(p),FramePayloadMax,err);
}
class WinrtApartment final{public:bool initialize()noexcept{try{winrt::init_apartment(winrt::apartment_type::multi_threaded);initialized_=true;return true;}catch(...){return false;}}void reset()noexcept{if(initialized_){winrt::uninit_apartment();initialized_=false;}}~WinrtApartment(){reset();}private:bool initialized_=false;};
int runWorker(const std::wstring&name){
 captureipc::WindowsNamedPipe pipe;std::string error;if(!pipe.connectClient(name,error)){std::cerr<<"worker pipe connect failed: "<<error<<'\n';return 10;}
 captureipc::WireMessage hello;if(!pipe.receive(hello,ControlMax,IoDeadline,error)){std::cerr<<"worker Hello receive failed: "<<error<<'\n';return 11;}
 captureipc::HandshakeDescriptor handshake,peerHandshake;std::vector<std::byte>handshakeBytes;if(hello.type!=captureipc::MessageType::Hello||!hello.requestId||captureipc::isZeroNonce(hello.sessionNonce)||captureipc::decodeHandshakeDescriptor(hello.payload,peerHandshake)!=captureipc::ProtocolError::None)return 12;handshake=peerHandshake;if(captureipc::encodeHandshakeDescriptor(handshake,handshakeBytes)!=captureipc::ProtocolError::None||handshakeBytes!=hello.payload)return 12;
 captureipc::WireMessage ack;ack.type=captureipc::MessageType::HelloAck;ack.requestId=hello.requestId;ack.sessionNonce=hello.sessionNonce;ack.payload=handshakeBytes;if(!pipe.send(ack,ControlMax,IoDeadline,error))return 13;
 const bool diagnosticsEnabled=(peerHandshake.flags&1U)!=0;framecore::diagnostics::Collector diagnostics;std::unique_ptr<framecore::IFrameSource>source;std::uint64_t sequence=0,sourceGeneration=0,currentRequestId=0;captureipc::WorkerSourceType activeType=captureipc::WorkerSourceType::RecordedFile;captureipc::SourceConfiguration activeConfiguration;WinrtApartment winrtApartment;
 auto backendFor=[&](captureipc::WorkerSourceType type){switch(type){case captureipc::WorkerSourceType::DirectWindow:return framecore::diagnostics::Backend::WindowsGraphicsCapture;case captureipc::WorkerSourceType::RecordedFile:return framecore::diagnostics::Backend::OpenCvVideoCapture;case captureipc::WorkerSourceType::WebcamDevice:return activeConfiguration.webcamSymbolicLinkUtf8.empty()?framecore::diagnostics::Backend::OpenCvVideoCapture:framecore::diagnostics::Backend::MediaFoundationSourceReader;}return framecore::diagnostics::Backend::Unknown;};
 auto recordTiming=[&](captureipc::WorkerSourceType type,framecore::diagnostics::Operation operation,framecore::diagnostics::Outcome outcome,std::uint64_t requestId,std::uint64_t generation,framecore::diagnostics::ClockSample start,framecore::diagnostics::ClockSample end,framecore::diagnostics::Stage stage=framecore::diagnostics::Stage::Unknown){if(!diagnosticsEnabled)return;framecore::diagnostics::LifecycleRecord r;r.backend=backendFor(type);r.operation=operation;r.outcome=outcome;r.requestId=requestId;r.sourceGeneration=generation;r.startTicks=start.ticks;r.endTicks=end.ticks;r.qpcFrequency=start.frequency;r.clockDomain=start.domain;r.stage=stage;if(start.domain==0||start.domain!=end.domain||start.frequency!=end.frequency){r.outcome=framecore::diagnostics::Outcome::NotObservable;r.clockDomain=0;r.qpcFrequency=0;r.startTicks=0;r.endTicks=0;}diagnostics.record(r);};
 auto closeSource=[&](){if(source){source->setDiagnosticsContext(diagnosticsEnabled ? &diagnostics : nullptr,currentRequestId,sourceGeneration);const auto start=framecore::diagnostics::sampleClock();source->close();const auto end=framecore::diagnostics::sampleClock();recordTiming(activeType,framecore::diagnostics::Operation::Close,framecore::diagnostics::Outcome::Completed,currentRequestId,sourceGeneration,start,end);source.reset();}winrtApartment.reset();sequence=0;activeConfiguration={};};
 for(;;){
  captureipc::WireMessage req;if(!pipe.receive(req,ControlMax,IoDeadline,error)){std::cerr<<"worker receive failed: "<<error<<'\n';return 14;}
  currentRequestId=req.requestId;if(req.sessionNonce!=hello.sessionNonce){if(!sendError(pipe,req,captureipc::WorkerErrorCode::SessionMismatch,"Session nonce mismatch.",error))return 15;return 16;}
  if(req.type==captureipc::MessageType::Shutdown){if(!req.payload.empty())return 17;closeSource();auto snapshot=diagnostics.snapshot();if(!diagnosticsEnabled)snapshot.complete=false;std::vector<std::byte>payload;if(captureipc::encodeDiagnosticsSnapshot(snapshot,payload)!=captureipc::ProtocolError::None)return 17;if(!sendResponse(pipe,req,captureipc::MessageType::ShutdownResult,std::move(payload),ControlMax,error))return 17;return 0;}
  if(req.type==captureipc::MessageType::Hello||req.type==captureipc::MessageType::HelloAck)return 18;
  if(req.type==captureipc::MessageType::DiagnosticsSnapshot){if(!diagnosticsEnabled){if(!sendError(pipe,req,captureipc::WorkerErrorCode::InvalidCommand,"Diagnostics are disabled for this worker session.",error))return 29;continue;}if(req.payload.size()!=8)return 29;std::uint64_t cursor=0;for(unsigned i=0;i<8;++i)cursor|=static_cast<std::uint64_t>(std::to_integer<unsigned char>(req.payload[i]))<<(i*8U);auto snapshot=diagnostics.snapshot(cursor);std::vector<std::byte>payload;if(captureipc::encodeDiagnosticsSnapshot(snapshot,payload)!=captureipc::ProtocolError::None)return 29;if(!sendResponse(pipe,req,captureipc::MessageType::DiagnosticsSnapshotResult,std::move(payload),ControlMax,error))return 29;continue;}
  if(req.type==captureipc::MessageType::Open){
   captureipc::SourceConfiguration config;if(captureipc::decodeSourceConfiguration(req.payload,config)!=captureipc::ProtocolError::None){if(!sendError(pipe,req,captureipc::WorkerErrorCode::InvalidSourceConfiguration,"Open requires a supported versioned source configuration.",error))return 19;continue;}
   if(sourceGeneration==std::numeric_limits<std::uint64_t>::max()){if(!sendError(pipe,req,captureipc::WorkerErrorCode::SourceOpenFailed,"Source generation counter is exhausted.",error))return 20;continue;}
   closeSource();activeType=config.type;activeConfiguration=config;
   if(config.type==captureipc::WorkerSourceType::DirectWindow){if(!captureipc::validateDirectWindowIdentity(config)){if(!sendError(pipe,req,captureipc::WorkerErrorCode::InvalidSourceConfiguration,"Selected HWND identity is stale or invalid.",error))return 20;continue;}if(!winrtApartment.initialize()){if(!sendError(pipe,req,captureipc::WorkerErrorCode::BackendNotAvailable,"Could not initialize Direct worker WinRT MTA.",error))return 20;continue;}}
   try{source=captureipc::createWorkerFrameSource(config,error);}catch(...){source.reset();}
   if(source)source->setDiagnosticsContext(diagnosticsEnabled ? &diagnostics : nullptr,req.requestId,sourceGeneration+1);
   const auto openStarted=framecore::diagnostics::sampleClock();bool opened=false;bool openThrew=false;try{opened=source&&source->open();}catch(...){opened=false;openThrew=true;}const auto openEnded=framecore::diagnostics::sampleClock();recordTiming(config.type,framecore::diagnostics::Operation::Open,openThrew?framecore::diagnostics::Outcome::BackendError:(opened?framecore::diagnostics::Outcome::Completed:framecore::diagnostics::Outcome::BackendError),req.requestId,sourceGeneration+1,openStarted,openEnded);
   if(!opened){closeSource();if(!sendError(pipe,req,captureipc::WorkerErrorCode::SourceOpenFailed,"Requested capture source could not be opened.",error))return 20;continue;}
   activeType=config.type;activeConfiguration=config;sequence=0;++sourceGeneration;captureipc::SourceMetadata metadata;metadata.sourceGeneration=sourceGeneration;
   if(auto*recorded=dynamic_cast<recorded::RecordedFrameSource*>(source.get())){
    const double durationMs=recorded->durationSeconds()*1000.0;if(!std::isfinite(durationMs)||durationMs<=0.0||durationMs>static_cast<double>(std::numeric_limits<std::uint64_t>::max())/1.0e6){closeSource();if(!sendError(pipe,req,captureipc::WorkerErrorCode::SourceOpenFailed,"Recorded duration is invalid or unsupported.",error))return 21;continue;}
    const auto durationNs=static_cast<std::uint64_t>(durationMs*1.0e6);const double startMs=static_cast<double>(config.rangeStartNanoseconds)/1.0e6;const double endMs=config.rangeEndNanoseconds?static_cast<double>(config.rangeEndNanoseconds)/1.0e6:durationMs;
    if(endMs>durationMs||startMs>=endMs||!recorded->setRangeMilliseconds(startMs,endMs)){closeSource();if(!sendError(pipe,req,captureipc::WorkerErrorCode::InvalidSourceConfiguration,"Recorded range is outside media duration.",error))return 21;continue;}
    const double fps=recorded->fps();metadata.width=static_cast<std::uint32_t>(recorded->width());metadata.height=static_cast<std::uint32_t>(recorded->height());metadata.frameCount=recorded->frameCount();metadata.fpsMicro=std::isfinite(fps)&&fps>0.0?static_cast<std::uint64_t>(fps*1.0e6):0;metadata.durationNanoseconds=durationNs;
   }
   std::vector<std::byte>payload;if(captureipc::encodeSourceMetadata(metadata,payload)!=captureipc::ProtocolError::None){closeSource();if(!sendError(pipe,req,captureipc::WorkerErrorCode::SourceOpenFailed,"Source metadata failed validation.",error))return 21;continue;}
   if(!sendResponse(pipe,req,captureipc::MessageType::OpenResult,std::move(payload),ControlMax,error))return 21;continue;
  }
  if(req.type==captureipc::MessageType::Read){
   if(!req.payload.empty()||!source){if(!sendError(pipe,req,captureipc::WorkerErrorCode::InvalidCommand,"Read requires an opened source and empty payload.",error))return 22;continue;}
   if(activeType==captureipc::WorkerSourceType::DirectWindow&&!captureipc::validateDirectWindowIdentity(activeConfiguration)){closeSource();if(!sendResponse(pipe,req,captureipc::MessageType::SourceLost,{},ControlMax,error))return 24;continue;}
   if(!source->isOpened()){closeSource();if(activeType==captureipc::WorkerSourceType::RecordedFile){if(!sendResponse(pipe,req,captureipc::MessageType::EndOfStream,{},ControlMax,error))return 24;}else if(!sendResponse(pipe,req,captureipc::MessageType::SourceLost,{},ControlMax,error))return 24;continue;}
   source->setDiagnosticsContext(diagnosticsEnabled ? &diagnostics : nullptr,req.requestId,sourceGeneration);framecore::RawFrame frame;bool ok=false;const auto readStarted=framecore::diagnostics::sampleClock();bool readThrew=false;try{ok=source->read(frame);}catch(...){readThrew=true;}const auto readEnded=framecore::diagnostics::sampleClock();recordTiming(activeType,framecore::diagnostics::Operation::Read,readThrew?framecore::diagnostics::Outcome::BackendError:(ok&&!frame.image.empty()?framecore::diagnostics::Outcome::Completed:(activeType==captureipc::WorkerSourceType::RecordedFile?framecore::diagnostics::Outcome::EndOfStream:framecore::diagnostics::Outcome::NoFrameYet)),req.requestId,sourceGeneration,readStarted,readEnded);if(readThrew){if(!sendError(pipe,req,captureipc::WorkerErrorCode::SourceReadFailed,"Capture source threw during read.",error))return 23;continue;}
   if(!ok||frame.image.empty()){
    if(activeType==captureipc::WorkerSourceType::RecordedFile){if(!sendResponse(pipe,req,captureipc::MessageType::EndOfStream,{},ControlMax,error))return 24;continue;}
    if(!source->isOpened()){closeSource();if(!sendResponse(pipe,req,captureipc::MessageType::SourceLost,{},ControlMax,error))return 24;continue;}
    if(!sendResponse(pipe,req,captureipc::MessageType::NoFrameYet,{},ControlMax,error))return 24;continue;
   }
   std::uint64_t displayNumber=sequence;if(auto*recorded=dynamic_cast<recorded::RecordedFrameSource*>(source.get()))displayNumber=recorded->currentFrameNumber();
   if(!sendFrame(pipe,req,frame,++sequence,sourceGeneration,displayNumber,error)){std::cerr<<"worker frame transfer failed: "<<error<<'\n';return 25;}continue;
  }
  if(req.type==captureipc::MessageType::Seek){
   captureipc::SeekRequest seek;if(captureipc::decodeSeekRequest(req.payload,seek)!=captureipc::ProtocolError::None||!source||!source->isOpened()||activeType!=captureipc::WorkerSourceType::RecordedFile){if(!sendError(pipe,req,captureipc::WorkerErrorCode::InvalidCommand,"Seek is supported only for an opened Recorded source.",error))return 27;continue;}
   source->setDiagnosticsContext(diagnosticsEnabled ? &diagnostics : nullptr,req.requestId,sourceGeneration);auto*recorded=dynamic_cast<recorded::RecordedFrameSource*>(source.get());const auto seekStarted=framecore::diagnostics::sampleClock();const double targetMs=static_cast<double>(seek.targetNanoseconds)/1.0e6;const double startMs=static_cast<double>(seek.rangeStartNanoseconds)/1.0e6;const double endMs=static_cast<double>(seek.rangeEndNanoseconds)/1.0e6;
   const bool seekOk=recorded&&recorded->setRangeMilliseconds(startMs,endMs)&&(targetMs<=startMs||recorded->seekMilliseconds(targetMs));const auto seekEnded=framecore::diagnostics::sampleClock();recordTiming(activeType,framecore::diagnostics::Operation::Seek,seekOk?framecore::diagnostics::Outcome::Completed:framecore::diagnostics::Outcome::BackendError,req.requestId,sourceGeneration,seekStarted,seekEnded);if(!seekOk){if(!sendError(pipe,req,captureipc::WorkerErrorCode::InvalidCommand,"Recorded seek or range update was rejected.",error))return 27;continue;}
   if(!sendResponse(pipe,req,captureipc::MessageType::SeekResult,{},ControlMax,error))return 27;continue;
  }
  if(req.type==captureipc::MessageType::Close){if(!req.payload.empty()){if(!sendError(pipe,req,captureipc::WorkerErrorCode::InvalidCommand,"Close payload must be empty.",error))return 26;continue;}closeSource();if(!sendResponse(pipe,req,captureipc::MessageType::Status,{},ControlMax,error))return 27;continue;}
  if(!sendError(pipe,req,captureipc::WorkerErrorCode::InvalidCommand,"Command is not implemented by the capture worker.",error))return 28;
 }
}
}
int wmain(int argc,wchar_t**argv){if(argc!=3||std::wcscmp(argv[1],L"--pipe")!=0||!argv[2]||!argv[2][0]){std::wcerr<<L"Usage: InputSourceWorker.exe --pipe <local-pipe-name>\n";return 2;}return runWorker(argv[2]);}
#endif
