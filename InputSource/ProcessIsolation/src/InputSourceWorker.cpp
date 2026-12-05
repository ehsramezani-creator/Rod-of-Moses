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
 if(f.geometry){captureipc::SourceGeometryDescriptor g;g.version=f.geometry->version;g.revision=f.geometry->revision;g.sourceWidth=f.geometry->sourceWidth;g.sourceHeight=f.geometry->sourceHeight;g.space=static_cast<captureipc::SourceGeometrySpace>(f.geometry->space);g.sourceToDesktopAvailable=f.geometry->sourceToDesktopAvailable;if(g.sourceToDesktopAvailable)g.sourceToDesktop=f.geometry->sourceToDesktop;g.rectifiedToSourceAvailable=f.geometry->rectifiedToSourceAvailable;g.calibrationRevision=f.geometry->calibrationRevision;if(g.rectifiedToSourceAvailable)g.rectifiedToSource=f.geometry->rectifiedToSource;d.geometry=g;}
 if(captureipc::validateFrameDescriptor(d,MaxWidth,MaxHeight,MaxFrameBytes)!=captureipc::ProtocolError::None)return sendError(pipe,req,captureipc::WorkerErrorCode::InvalidFrame,"Frame descriptor failed protocol validation.",err);
 std::vector<std::byte>p;if(captureipc::encodeFrameDescriptor(d,p)!=captureipc::ProtocolError::None)return sendError(pipe,req,captureipc::WorkerErrorCode::InvalidFrame,"Frame descriptor encoding failed.",err);
 p.reserve(captureipc::FrameDescriptorWireSize+static_cast<std::size_t>(bytes));for(int y=0;y<bgr.rows;++y){const auto*row=bgr.ptr<std::uint8_t>(y);for(std::uint64_t x=0;x<stride;++x)p.push_back(static_cast<std::byte>(row[x]));}
 return sendResponse(pipe,req,captureipc::MessageType::Frame,std::move(p),FramePayloadMax,err);
}
class WinrtApartment final{public:bool initialize()noexcept{try{winrt::init_apartment(winrt::apartment_type::multi_threaded);initialized_=true;return true;}catch(...){return false;}}void reset()noexcept{if(initialized_){winrt::uninit_apartment();initialized_=false;}}~WinrtApartment(){reset();}private:bool initialized_=false;};

std::uint64_t currentQpcTicks() noexcept
{
    LARGE_INTEGER value{};
    return QueryPerformanceCounter(&value) && value.QuadPart >= 0
        ? static_cast<std::uint64_t>(value.QuadPart) : 0;
}

class ScopedWorkerDiagnostic final
{
public:
    ScopedWorkerDiagnostic(captureipc::CaptureDiagnosticsCollector& collector,
        captureipc::DiagnosticOperation operation, std::uint64_t requestId,
        std::uint64_t sourceGeneration, std::uint64_t qpcFrequency,
        bool retainInRing = true) noexcept
        : collector_(collector), active_(collector.enabled()), retainInRing_(retainInRing)
    {
        if (!active_)
            return;
        record_.operationId = collector_.nextOperationId();
        record_.requestId = requestId;
        record_.sourceGeneration = sourceGeneration;
        record_.operation = operation;
        record_.outcome = captureipc::DiagnosticOutcome::BackendError;
        record_.qpcFrequency = qpcFrequency;
        record_.startQpcTicks = currentQpcTicks();
    }

    ~ScopedWorkerDiagnostic()
    {
        if (!active_)
            return;
        record_.endQpcTicks = currentQpcTicks();
        collector_.record(record_, retainInRing_);
    }

    void setOutcome(captureipc::DiagnosticOutcome outcome) noexcept
    {
        record_.outcome = outcome;
    }

private:
    captureipc::CaptureDiagnosticsCollector& collector_;
    bool active_ = false;
    bool retainInRing_ = true;
    captureipc::DiagnosticRecord record_{};
};
int runWorker(const std::wstring&name){
 captureipc::WindowsNamedPipe pipe;std::string error;if(!pipe.connectClient(name,error)){std::cerr<<"worker pipe connect failed: "<<error<<'\n';return 10;}
 captureipc::WireMessage hello;if(!pipe.receive(hello,ControlMax,IoDeadline,error)){std::cerr<<"worker Hello receive failed: "<<error<<'\n';return 11;}
 std::uint16_t peerMajor=0,peerMinor=0;bool diagnosticsEnabled=false;
 if(hello.type!=captureipc::MessageType::Hello||!hello.requestId||captureipc::isZeroNonce(hello.sessionNonce)||
    captureipc::decodeProtocolVersionPayload(hello.payload,peerMajor,peerMinor,diagnosticsEnabled)!=captureipc::ProtocolError::None||
    peerMajor!=captureipc::ProtocolMajor||peerMinor!=captureipc::ProtocolMinor)return 12;
 captureipc::WireMessage ack;ack.type=captureipc::MessageType::HelloAck;ack.requestId=hello.requestId;ack.sessionNonce=hello.sessionNonce;
 if(captureipc::encodeProtocolVersionPayload(ack.payload,diagnosticsEnabled)!=captureipc::ProtocolError::None||
    !pipe.send(ack,ControlMax,IoDeadline,error))return 13;
 LARGE_INTEGER diagnosticsFrequency{};QueryPerformanceFrequency(&diagnosticsFrequency);
 const auto qpcFrequency=diagnosticsFrequency.QuadPart>0?static_cast<std::uint64_t>(diagnosticsFrequency.QuadPart):0;
 captureipc::CaptureDiagnosticsCollector diagnostics(qpcFrequency);diagnostics.setEnabled(diagnosticsEnabled);
 std::unique_ptr<framecore::IFrameSource>source;std::uint64_t sequence=0,sourceGeneration=0;captureipc::WorkerSourceType activeType=captureipc::WorkerSourceType::RecordedFile;captureipc::SourceConfiguration activeConfiguration;WinrtApartment winrtApartment;
 auto closeSource=[&](std::uint64_t requestId=0){if(source){ScopedWorkerDiagnostic operation(diagnostics,captureipc::DiagnosticOperation::Close,requestId,sourceGeneration,qpcFrequency);source->close();operation.setOutcome(captureipc::DiagnosticOutcome::Completed);source.reset();}winrtApartment.reset();sequence=0;activeConfiguration={};};
 for(;;){
  captureipc::WireMessage req;if(!pipe.receive(req,ControlMax,IoDeadline,error)){std::cerr<<"worker receive failed: "<<error<<'\n';return 14;}
  if(req.sessionNonce!=hello.sessionNonce){if(!sendError(pipe,req,captureipc::WorkerErrorCode::SessionMismatch,"Session nonce mismatch.",error))return 15;return 16;}
  if(req.type==captureipc::MessageType::Shutdown){
   if(!req.payload.empty())return 17;
   {ScopedWorkerDiagnostic shutdownOperation(diagnostics,captureipc::DiagnosticOperation::Shutdown,req.requestId,sourceGeneration,qpcFrequency);closeSource(req.requestId);shutdownOperation.setOutcome(captureipc::DiagnosticOutcome::Completed);}
   const auto snapshot=diagnostics.snapshot(0);std::vector<std::byte>payload;
   if(captureipc::encodeDiagnosticsSnapshot(snapshot,payload)!=captureipc::ProtocolError::None)return 171;
   if(!sendResponse(pipe,req,captureipc::MessageType::ShutdownResult,std::move(payload),ControlMax,error))return 172;
   return 0;
  }
  if(req.type==captureipc::MessageType::Hello||req.type==captureipc::MessageType::HelloAck)return 18;
  if(req.type==captureipc::MessageType::DiagnosticsSnapshot){std::uint64_t cursor=0;if(!diagnosticsEnabled||captureipc::decodeDiagnosticsCursor(req.payload,cursor)!=captureipc::ProtocolError::None){if(!sendError(pipe,req,captureipc::WorkerErrorCode::InvalidCommand,"Diagnostics snapshot is disabled or its cursor is malformed.",error))return 181;continue;}const auto snapshot=diagnostics.snapshot(cursor);std::vector<std::byte>payload;if(captureipc::encodeDiagnosticsSnapshot(snapshot,payload)!=captureipc::ProtocolError::None){if(!sendError(pipe,req,captureipc::WorkerErrorCode::InvalidCommand,"Diagnostics snapshot could not be encoded within its fixed bound.",error))return 182;continue;}if(!sendResponse(pipe,req,captureipc::MessageType::DiagnosticsSnapshotResult,std::move(payload),ControlMax,error))return 183;continue;}
  if(req.type==captureipc::MessageType::Open){
   ScopedWorkerDiagnostic openOperation(diagnostics,captureipc::DiagnosticOperation::Open,req.requestId,sourceGeneration+1,qpcFrequency);
   captureipc::SourceConfiguration config;if(captureipc::decodeSourceConfiguration(req.payload,config)!=captureipc::ProtocolError::None){openOperation.setOutcome(captureipc::DiagnosticOutcome::InvalidRequest);if(!sendError(pipe,req,captureipc::WorkerErrorCode::InvalidSourceConfiguration,"Open requires a supported versioned source configuration.",error))return 19;continue;}
   if(sourceGeneration==std::numeric_limits<std::uint64_t>::max()){openOperation.setOutcome(captureipc::DiagnosticOutcome::InvalidRequest);if(!sendError(pipe,req,captureipc::WorkerErrorCode::SourceOpenFailed,"Source generation counter is exhausted.",error))return 20;continue;}
   closeSource();
   if(config.type==captureipc::WorkerSourceType::DirectWindow){if(!captureipc::validateDirectWindowIdentity(config)){if(!sendError(pipe,req,captureipc::WorkerErrorCode::InvalidSourceConfiguration,"Selected HWND identity is stale or invalid.",error))return 20;continue;}if(!winrtApartment.initialize()){if(!sendError(pipe,req,captureipc::WorkerErrorCode::BackendNotAvailable,"Could not initialize Direct worker WinRT MTA.",error))return 20;continue;}}
   try{source=captureipc::createWorkerFrameSource(config,error);}catch(...){source.reset();}
   bool opened=false;try{opened=source&&source->open();}catch(...){opened=false;}
   if(!opened){openOperation.setOutcome(captureipc::DiagnosticOutcome::BackendError);closeSource(req.requestId);if(!sendError(pipe,req,captureipc::WorkerErrorCode::SourceOpenFailed,"Requested capture source could not be opened.",error))return 20;continue;}
   activeType=config.type;activeConfiguration=config;sequence=0;++sourceGeneration;captureipc::SourceMetadata metadata;metadata.sourceGeneration=sourceGeneration;
   captureipc::DiagnosticBackend diagnosticBackend=captureipc::DiagnosticBackend::Unknown;
   if(config.type==captureipc::WorkerSourceType::DirectWindow)diagnosticBackend=captureipc::DiagnosticBackend::DirectWgc;
   else if(config.type==captureipc::WorkerSourceType::RecordedFile)diagnosticBackend=captureipc::DiagnosticBackend::RecordedOpenCv;
   else if(config.type==captureipc::WorkerSourceType::WebcamDevice){
    if(auto*webcam=dynamic_cast<framecore::WebcamFrameSource*>(source.get())){
     const auto backend=webcam->backendKind();
     diagnosticBackend=backend==WebcamCapture::BackendKind::MediaFoundationAsync
      ?captureipc::DiagnosticBackend::WebcamMediaFoundation
      :backend==WebcamCapture::BackendKind::OpenCv
       ?captureipc::DiagnosticBackend::WebcamOpenCvFallback
       :captureipc::DiagnosticBackend::Unknown;
    }
   }

   diagnostics.setContext(static_cast<std::uint16_t>(config.type),diagnosticBackend,sourceGeneration);
   if(auto*recorded=dynamic_cast<recorded::RecordedFrameSource*>(source.get())){
    const double durationMs=recorded->durationSeconds()*1000.0;if(!std::isfinite(durationMs)||durationMs<=0.0||durationMs>static_cast<double>(std::numeric_limits<std::uint64_t>::max())/1.0e6){closeSource();if(!sendError(pipe,req,captureipc::WorkerErrorCode::SourceOpenFailed,"Recorded duration is invalid or unsupported.",error))return 21;continue;}
    const auto durationNs=static_cast<std::uint64_t>(durationMs*1.0e6);const double startMs=static_cast<double>(config.rangeStartNanoseconds)/1.0e6;const double endMs=config.rangeEndNanoseconds?static_cast<double>(config.rangeEndNanoseconds)/1.0e6:durationMs;
    if(endMs>durationMs||startMs>=endMs||!recorded->setRangeMilliseconds(startMs,endMs)){closeSource();if(!sendError(pipe,req,captureipc::WorkerErrorCode::InvalidSourceConfiguration,"Recorded range is outside media duration.",error))return 21;continue;}
    const double fps=recorded->fps();metadata.width=static_cast<std::uint32_t>(recorded->width());metadata.height=static_cast<std::uint32_t>(recorded->height());metadata.frameCount=recorded->frameCount();metadata.fpsMicro=std::isfinite(fps)&&fps>0.0?static_cast<std::uint64_t>(fps*1.0e6):0;metadata.durationNanoseconds=durationNs;
   }
   std::vector<std::byte>payload;if(captureipc::encodeSourceMetadata(metadata,payload)!=captureipc::ProtocolError::None){closeSource();if(!sendError(pipe,req,captureipc::WorkerErrorCode::SourceOpenFailed,"Source metadata failed validation.",error))return 21;continue;}
   if(!sendResponse(pipe,req,captureipc::MessageType::OpenResult,std::move(payload),ControlMax,error))return 21;openOperation.setOutcome(captureipc::DiagnosticOutcome::Completed);continue;
  }
  if(req.type==captureipc::MessageType::Read){
   ScopedWorkerDiagnostic readOperation(diagnostics,captureipc::DiagnosticOperation::Read,req.requestId,sourceGeneration,qpcFrequency,false);
   if(!req.payload.empty()||!source){readOperation.setOutcome(captureipc::DiagnosticOutcome::InvalidRequest);if(!sendError(pipe,req,captureipc::WorkerErrorCode::InvalidCommand,"Read requires an opened source and empty payload.",error))return 22;continue;}
   if(activeType==captureipc::WorkerSourceType::DirectWindow&&!captureipc::validateDirectWindowIdentity(activeConfiguration)){readOperation.setOutcome(captureipc::DiagnosticOutcome::SourceLost);closeSource(req.requestId);if(!sendResponse(pipe,req,captureipc::MessageType::SourceLost,{},ControlMax,error))return 24;continue;}
   if(!source->isOpened()){readOperation.setOutcome(activeType==captureipc::WorkerSourceType::RecordedFile?captureipc::DiagnosticOutcome::EndOfStream:captureipc::DiagnosticOutcome::SourceLost);closeSource(req.requestId);if(activeType==captureipc::WorkerSourceType::RecordedFile){readOperation.setOutcome(captureipc::DiagnosticOutcome::EndOfStream);if(!sendResponse(pipe,req,captureipc::MessageType::EndOfStream,{},ControlMax,error))return 24;}else if(!sendResponse(pipe,req,captureipc::MessageType::SourceLost,{},ControlMax,error))return 24;continue;}
   framecore::RawFrame frame;bool ok=false;try{ok=source->read(frame);}catch(...){readOperation.setOutcome(captureipc::DiagnosticOutcome::BackendError);if(!sendError(pipe,req,captureipc::WorkerErrorCode::SourceReadFailed,"Capture source threw during read.",error))return 23;continue;}
   if(!ok||frame.image.empty()){
    if(activeType==captureipc::WorkerSourceType::RecordedFile){if(!sendResponse(pipe,req,captureipc::MessageType::EndOfStream,{},ControlMax,error))return 24;continue;}
    if(!source->isOpened()){readOperation.setOutcome(captureipc::DiagnosticOutcome::SourceLost);closeSource(req.requestId);if(!sendResponse(pipe,req,captureipc::MessageType::SourceLost,{},ControlMax,error))return 24;continue;}
    readOperation.setOutcome(captureipc::DiagnosticOutcome::NoFrameYet);if(!sendResponse(pipe,req,captureipc::MessageType::NoFrameYet,{},ControlMax,error))return 24;continue;
   }
   std::uint64_t displayNumber=sequence;if(auto*recorded=dynamic_cast<recorded::RecordedFrameSource*>(source.get()))displayNumber=recorded->currentFrameNumber();
   if(!sendFrame(pipe,req,frame,++sequence,sourceGeneration,displayNumber,error)){readOperation.setOutcome(captureipc::DiagnosticOutcome::TransportError);std::cerr<<"worker frame transfer failed: "<<error<<'\n';return 25;}readOperation.setOutcome(captureipc::DiagnosticOutcome::Completed);continue;
  }
  if(req.type==captureipc::MessageType::Seek){
   ScopedWorkerDiagnostic seekOperation(diagnostics,captureipc::DiagnosticOperation::Seek,req.requestId,sourceGeneration,qpcFrequency);
   captureipc::SeekRequest seek;if(captureipc::decodeSeekRequest(req.payload,seek)!=captureipc::ProtocolError::None||!source||!source->isOpened()||activeType!=captureipc::WorkerSourceType::RecordedFile){seekOperation.setOutcome(captureipc::DiagnosticOutcome::InvalidRequest);if(!sendError(pipe,req,captureipc::WorkerErrorCode::InvalidCommand,"Seek is supported only for an opened Recorded source.",error))return 27;continue;}
   auto*recorded=dynamic_cast<recorded::RecordedFrameSource*>(source.get());const double targetMs=static_cast<double>(seek.targetNanoseconds)/1.0e6;const double startMs=static_cast<double>(seek.rangeStartNanoseconds)/1.0e6;const double endMs=static_cast<double>(seek.rangeEndNanoseconds)/1.0e6;
   if(!recorded||!recorded->setRangeMilliseconds(startMs,endMs)||(targetMs>startMs&&!recorded->seekMilliseconds(targetMs))){if(!sendError(pipe,req,captureipc::WorkerErrorCode::InvalidCommand,"Recorded seek or range update was rejected.",error))return 27;continue;}
   if(!sendResponse(pipe,req,captureipc::MessageType::SeekResult,{},ControlMax,error))return 27;seekOperation.setOutcome(captureipc::DiagnosticOutcome::Completed);continue;
  }
  if(req.type==captureipc::MessageType::Close){if(!req.payload.empty()){if(!sendError(pipe,req,captureipc::WorkerErrorCode::InvalidCommand,"Close payload must be empty.",error))return 26;continue;}closeSource();if(!sendResponse(pipe,req,captureipc::MessageType::Status,{},ControlMax,error))return 27;continue;}
  if(!sendError(pipe,req,captureipc::WorkerErrorCode::InvalidCommand,"Command is not implemented by the capture worker.",error))return 28;
 }
}
}
int wmain(int argc,wchar_t**argv){if(argc!=3||std::wcscmp(argv[1],L"--pipe")!=0||!argv[2]||!argv[2][0]){std::wcerr<<L"Usage: InputSourceWorker.exe --pipe <local-pipe-name>\n";return 2;}return runWorker(argv[2]);}
#endif
