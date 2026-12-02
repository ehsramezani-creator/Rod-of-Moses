#include "WindowsNamedPipe.h"
#include "CaptureWorkerSourceFactory.h"
#ifdef _WIN32
#include <Windows.h>
#include <opencv2/core.hpp>
#include <chrono>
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
bool sendResponse(captureipc::WindowsNamedPipe&pipe,const captureipc::WireMessage&req,captureipc::MessageType type,std::vector<std::byte>payload,std::size_t max,std::string&err){
 captureipc::WireMessage r;r.type=type;r.requestId=req.requestId;r.sessionNonce=req.sessionNonce;r.payload=std::move(payload);return pipe.send(r,max,IoDeadline,err);
}
bool sendError(captureipc::WindowsNamedPipe&pipe,const captureipc::WireMessage&req,captureipc::WorkerErrorCode code,const char*message,std::string&err){
 std::vector<std::byte>p;append32(p,static_cast<std::uint32_t>(code));for(unsigned char c:std::string(message))p.push_back(static_cast<std::byte>(c));return sendResponse(pipe,req,captureipc::MessageType::Error,std::move(p),ControlMax,err);
}
bool sendFrame(captureipc::WindowsNamedPipe&pipe,const captureipc::WireMessage&req,const framecore::RawFrame&f,std::uint64_t sequence,std::uint64_t generation,std::string&err){
 if(f.image.empty()||f.image.type()!=CV_8UC3||f.image.cols<=0||f.image.rows<=0||f.image.cols>static_cast<int>(MaxWidth)||f.image.rows>static_cast<int>(MaxHeight))
  return sendError(pipe,req,captureipc::WorkerErrorCode::InvalidFrame,"Recorded backend returned an unsupported frame shape or pixel type.",err);
 const auto w=static_cast<std::uint32_t>(f.image.cols),h=static_cast<std::uint32_t>(f.image.rows);const std::uint64_t stride=static_cast<std::uint64_t>(w)*3,bytes=stride*h;
 if(stride>std::numeric_limits<std::uint32_t>::max()||!bytes||bytes>MaxFrameBytes)return sendError(pipe,req,captureipc::WorkerErrorCode::InvalidFrame,"Recorded frame exceeds configured IPC bounds.",err);
 LARGE_INTEGER ticks{},freq{};if(!QueryPerformanceCounter(&ticks)||!QueryPerformanceFrequency(&freq)||ticks.QuadPart<0||freq.QuadPart<=0)return sendError(pipe,req,captureipc::WorkerErrorCode::InvalidFrame,"Worker monotonic clock query failed.",err);
 captureipc::FrameDescriptor d;d.width=w;d.height=h;d.rowStride=static_cast<std::uint32_t>(stride);d.pixelFormat=captureipc::PixelFormat::Bgr24;d.payloadBytes=bytes;d.sourceGeneration=generation;d.sequence=sequence;d.displayFrameNumber=sequence-1;d.capturedQpcTicks=ticks.QuadPart;d.qpcFrequency=freq.QuadPart;
 if(f.mediaTimestamp&&f.mediaTimestamp->isValid()){if(f.mediaTimestamp->value.count()<0)return sendError(pipe,req,captureipc::WorkerErrorCode::InvalidFrame,"Negative Recorded media timestamp rejected.",err);d.mediaTimestampNanoseconds=f.mediaTimestamp->value.count();d.mediaTimestampDomain=captureipc::MediaTimestampDomain::MediaTimeline;}
 if(captureipc::validateFrameDescriptor(d,MaxWidth,MaxHeight,MaxFrameBytes)!=captureipc::ProtocolError::None)return sendError(pipe,req,captureipc::WorkerErrorCode::InvalidFrame,"Frame descriptor failed protocol validation.",err);
 std::vector<std::byte>p;if(captureipc::encodeFrameDescriptor(d,p)!=captureipc::ProtocolError::None)return sendError(pipe,req,captureipc::WorkerErrorCode::InvalidFrame,"Frame descriptor encoding failed.",err);
 p.reserve(captureipc::FrameDescriptorWireSize+static_cast<std::size_t>(bytes));
 for(int y=0;y<f.image.rows;++y){const auto*row=f.image.ptr<std::uint8_t>(y);for(std::uint64_t x=0;x<stride;++x)p.push_back(static_cast<std::byte>(row[x]));}
 return sendResponse(pipe,req,captureipc::MessageType::Frame,std::move(p),FramePayloadMax,err);
}
int runWorker(const std::wstring&name){
 captureipc::WindowsNamedPipe pipe;std::string error;if(!pipe.connectClient(name,error)){std::cerr<<"worker pipe connect failed: "<<error<<'\n';return 10;}
 captureipc::WireMessage hello;if(!pipe.receive(hello,ControlMax,IoDeadline,error)){std::cerr<<"worker Hello receive failed: "<<error<<'\n';return 11;}
 if(hello.type!=captureipc::MessageType::Hello||!hello.payload.empty()||!hello.requestId||captureipc::isZeroNonce(hello.sessionNonce))return 12;
 captureipc::WireMessage ack;ack.type=captureipc::MessageType::HelloAck;ack.requestId=hello.requestId;ack.sessionNonce=hello.sessionNonce;if(!pipe.send(ack,ControlMax,IoDeadline,error))return 13;
 std::unique_ptr<framecore::IFrameSource>source;std::uint64_t sequence=0,sourceGeneration=0;
 for(;;){
  captureipc::WireMessage req;if(!pipe.receive(req,ControlMax,IoDeadline,error)){std::cerr<<"worker receive failed: "<<error<<'\n';return 14;}
  if(req.sessionNonce!=hello.sessionNonce){if(!sendError(pipe,req,captureipc::WorkerErrorCode::SessionMismatch,"Session nonce mismatch.",error))return 15;return 16;}
  if(req.type==captureipc::MessageType::Shutdown){if(!req.payload.empty())return 17;if(source)source->close();return 0;}
  if(req.type==captureipc::MessageType::Hello||req.type==captureipc::MessageType::HelloAck)return 18;
  if(req.type==captureipc::MessageType::Open){
   captureipc::SourceConfiguration config;if(captureipc::decodeSourceConfiguration(req.payload,config)!=captureipc::ProtocolError::None){if(!sendError(pipe,req,captureipc::WorkerErrorCode::InvalidSourceConfiguration,"Open requires a supported versioned Recorded-file configuration.",error))return 19;continue;}
   if(sourceGeneration==std::numeric_limits<std::uint64_t>::max()){if(!sendError(pipe,req,captureipc::WorkerErrorCode::SourceOpenFailed,"Source generation counter is exhausted.",error))return 20;continue;}
   try{if(source)source->close();source.reset();source=captureipc::createWorkerFrameSource(config,error);}catch(...){source.reset();}
   bool opened=false;try{opened=source&&source->open();}catch(...){opened=false;}
   if(!opened){source.reset();if(!sendError(pipe,req,captureipc::WorkerErrorCode::SourceOpenFailed,"Recorded video could not be opened.",error))return 20;continue;}
   ++sourceGeneration;sequence=0;if(!sendResponse(pipe,req,captureipc::MessageType::OpenResult,{},ControlMax,error))return 21;continue;
  }
  if(req.type==captureipc::MessageType::Read){
   if(!req.payload.empty()||!source||!source->isOpened()){if(!sendError(pipe,req,captureipc::WorkerErrorCode::InvalidCommand,"Read requires an opened source and empty payload.",error))return 22;continue;}
   framecore::RawFrame frame;bool ok=false;try{ok=source->read(frame);}catch(...){if(!sendError(pipe,req,captureipc::WorkerErrorCode::SourceReadFailed,"Recorded source threw during read.",error))return 23;continue;}
   if(!ok||frame.image.empty()){if(!sendResponse(pipe,req,captureipc::MessageType::NoFrame,{},ControlMax,error))return 24;continue;}
   if(!sendFrame(pipe,req,frame,++sequence,sourceGeneration,error)){std::cerr<<"worker frame transfer failed: "<<error<<'\n';return 25;}continue;
  }
  if(req.type==captureipc::MessageType::Close){
   if(!req.payload.empty()){if(!sendError(pipe,req,captureipc::WorkerErrorCode::InvalidCommand,"Close payload must be empty.",error))return 26;continue;}
   if(source)source->close();source.reset();sequence=0;if(!sendResponse(pipe,req,captureipc::MessageType::Status,{},ControlMax,error))return 27;continue;
  }
  if(!sendError(pipe,req,captureipc::WorkerErrorCode::InvalidCommand,"Command is not implemented by the Recorded worker.",error))return 28;
 }
}
}
int wmain(int argc,wchar_t**argv){if(argc!=3||std::wcscmp(argv[1],L"--pipe")!=0||!argv[2]||!argv[2][0]){std::wcerr<<L"Usage: InputSourceWorker.exe --pipe <local-pipe-name>\n";return 2;}return runWorker(argv[2]);}
#endif
