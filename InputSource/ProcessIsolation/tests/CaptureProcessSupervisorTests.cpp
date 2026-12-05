#include "CaptureProcessSupervisor.h"
#ifdef _WIN32
#include <Windows.h>
#include <opencv2/core.hpp>
#include <opencv2/videoio.hpp>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <string>
#include <vector>
#include <utility>
namespace {
constexpr std::uint32_t MaxW=8192,MaxH=8192;constexpr std::uint64_t MaxBytes=256ULL*1024ULL*1024ULL;
constexpr std::size_t MaxPayload=static_cast<std::size_t>(MaxBytes)+captureipc::FrameDescriptorWireSize;
void check(bool v,const char*m){if(!v){std::cerr<<"FAILED: "<<m<<'\n';std::exit(EXIT_FAILURE);}}
void runRecordedWorkerIntegration(const wchar_t*workerPath){
 const auto suffix=std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
 const auto video=std::filesystem::temp_directory_path()/("RodOfMoses_WorkerRecorded_"+suffix+".avi");
 {cv::VideoWriter writer(video.string(),cv::CAP_OPENCV_MJPEG,cv::VideoWriter::fourcc('M','J','P','G'),10.0,cv::Size(64,48));check(writer.isOpened(),"MJPEG fixture writer opens");for(int i=0;i<4;++i){cv::Mat image(48,64,CV_8UC3,cv::Scalar(i*35,90,150));writer.write(image);}writer.release();}
 captureipc::CaptureProcessSupervisor supervisor;std::string error;
 check(SetEnvironmentVariableW(L"ROD_CAPTURE_DIAGNOSTICS",L"1")!=0,"diagnostics opt-in set");const bool workerStarted=supervisor.start(workerPath,L"",MaxPayload,std::chrono::seconds(5),std::chrono::seconds(5),error);check(SetEnvironmentVariableW(L"ROD_CAPTURE_DIAGNOSTICS",nullptr)!=0,"diagnostics opt-in cleared");check(workerStarted,"Recorded worker starts and handshakes");
 captureipc::SourceConfiguration config;config.type=captureipc::WorkerSourceType::RecordedFile;config.filePathUtf8=video.string();std::vector<std::byte>openPayload;
 check(captureipc::encodeSourceConfiguration(config,openPayload)==captureipc::ProtocolError::None,"Recorded Open payload encoded");
 captureipc::WireMessage response;check(supervisor.request(captureipc::MessageType::Open,std::move(openPayload),std::chrono::seconds(5),std::chrono::seconds(5),response,error),"worker opens generated video");
 check(response.type==captureipc::MessageType::OpenResult,"OpenResult response type is defined");
 captureipc::SourceMetadata metadata;check(captureipc::decodeSourceMetadata(response.payload,metadata)==captureipc::ProtocolError::None,"OpenResult metadata decodes");
 check(metadata.width==64&&metadata.height==48&&metadata.frameCount==4&&metadata.sourceGeneration==1,"OpenResult reports fixture metadata");
 std::int64_t previous=-1;
 for(std::uint64_t seq=1;seq<=4;++seq){
  check(supervisor.request(captureipc::MessageType::Read,{},std::chrono::seconds(5),std::chrono::seconds(5),response,error),"Read response received");
  check(response.type==captureipc::MessageType::Frame&&response.payload.size()>=captureipc::FrameDescriptorWireSize,"video frame transferred");
  captureipc::FrameDescriptor d;check(captureipc::decodeFrameDescriptor(std::span<const std::byte>(response.payload.data(),captureipc::FrameDescriptorWireSize),d)==captureipc::ProtocolError::None,"frame descriptor decodes");
  check(captureipc::validateFrameDescriptor(d,MaxW,MaxH,MaxBytes)==captureipc::ProtocolError::None,"frame dimensions/stride/byte bounds validate");
  check(d.width==64&&d.height==48&&d.pixelFormat==captureipc::PixelFormat::Bgr24,"frame is packed BGR24 at fixture size");
  check(d.sourceGeneration==1&&d.sequence==seq&&d.displayFrameNumber==seq-1,"sequence and display index advance");
  check(response.payload.size()==captureipc::FrameDescriptorWireSize+d.payloadBytes,"wire payload length equals descriptor byte count");
  check(d.mediaTimestampDomain==captureipc::MediaTimestampDomain::MediaTimeline&&d.mediaTimestampNanoseconds>=previous,"Recorded media timestamp is preserved");
  previous=d.mediaTimestampNanoseconds;
 }
 check(supervisor.request(captureipc::MessageType::Read,{},std::chrono::seconds(5),std::chrono::seconds(5),response,error),"EOF response received");
 check(response.type==captureipc::MessageType::EndOfStream&&response.payload.empty(),"end of stream is EndOfStream");
 captureipc::SeekRequest seek{100000000ULL,100000000ULL,300000000ULL};std::vector<std::byte>seekPayload;
 check(captureipc::encodeSeekRequest(seek,seekPayload)==captureipc::ProtocolError::None,"range-bounded Seek payload encodes");
 check(supervisor.request(captureipc::MessageType::Seek,std::move(seekPayload),std::chrono::seconds(5),std::chrono::seconds(5),response,error),"worker applies range-bounded seek");
 if(response.type!=captureipc::MessageType::SeekResult||!response.payload.empty()){
  std::cerr<<"Seek diagnostic: response type="<<static_cast<unsigned>(response.type)
           <<" payload bytes="<<response.payload.size();
  if(response.type==captureipc::MessageType::Error&&response.payload.size()>=4){
   const auto*p=response.payload.data();const auto code=std::to_integer<unsigned>(p[0])|
    (std::to_integer<unsigned>(p[1])<<8U)|(std::to_integer<unsigned>(p[2])<<16U)|
    (std::to_integer<unsigned>(p[3])<<24U);
   std::cerr<<" worker error code="<<code<<" message=";
   for(std::size_t i=4;i<response.payload.size();++i)std::cerr<<static_cast<char>(std::to_integer<unsigned char>(response.payload[i]));
  }
  std::cerr<<'\\n';
 }
 check(response.type==captureipc::MessageType::SeekResult&&response.payload.empty(),"SeekResult is an empty acknowledgement");
 check(supervisor.request(captureipc::MessageType::Read,{},std::chrono::seconds(5),std::chrono::seconds(5),response,error),"first ranged frame received");
 check(response.type==captureipc::MessageType::Frame,"range start returns a frame");
 captureipc::FrameDescriptor ranged;check(captureipc::decodeFrameDescriptor(std::span<const std::byte>(response.payload.data(),captureipc::FrameDescriptorWireSize),ranged)==captureipc::ProtocolError::None,"ranged frame descriptor decodes");
 check(ranged.sequence==5&&ranged.displayFrameNumber==1&&ranged.mediaTimestampNanoseconds>=100000000ULL,"seek preserves monotonic IPC sequence and actual source frame number");
 check(supervisor.request(captureipc::MessageType::Read,{},std::chrono::seconds(5),std::chrono::seconds(5),response,error),"second ranged frame read completes");
 check(response.type==captureipc::MessageType::Frame,"frame inside the exclusive range is delivered");
 captureipc::FrameDescriptor rangedSecond;check(captureipc::decodeFrameDescriptor(std::span<const std::byte>(response.payload.data(),captureipc::FrameDescriptorWireSize),rangedSecond)==captureipc::ProtocolError::None,"second ranged descriptor decodes");
 check(rangedSecond.sequence==6&&rangedSecond.displayFrameNumber==2,"post-seek sequence stays monotonic and frame index advances");
 check(supervisor.request(captureipc::MessageType::Read,{},std::chrono::seconds(5),std::chrono::seconds(5),response,error),"exclusive range end response received");
 check(response.type==captureipc::MessageType::EndOfStream,"exclusive range end is enforced by worker");

 check(supervisor.request(captureipc::MessageType::Close,{},std::chrono::seconds(5),std::chrono::seconds(5),response,error),"Recorded source closes");
 check(response.type==captureipc::MessageType::Status&&response.payload.empty(),"Close returns Status");
 std::vector<std::byte> cursor(8, std::byte{0});
 check(supervisor.request(captureipc::MessageType::DiagnosticsSnapshot, std::move(cursor),
     std::chrono::seconds(5), std::chrono::seconds(5), response, error),
     "diagnostics snapshot request succeeds");
 framecore::diagnostics::Snapshot observed;
 check(response.type == captureipc::MessageType::DiagnosticsSnapshotResult &&
       captureipc::decodeDiagnosticsSnapshot(response.payload, observed) == captureipc::ProtocolError::None,
       "worker diagnostics snapshot decodes");
 check(observed.complete && observed.recordCount > 0, "enabled worker diagnostics retain lifecycle records");
 const auto openAggregate = observed.aggregates[static_cast<std::size_t>(framecore::diagnostics::Operation::Open)].count;
 const auto openCvOpenAggregate = observed.stageAggregates[static_cast<std::size_t>(framecore::diagnostics::Stage::OpenCvOpen)].count;
 std::size_t workerOpenRecords = 0;
 for (std::size_t i = 0; i < observed.recordCount; ++i) {
     const auto& record = observed.records[i];
     if (record.operation == framecore::diagnostics::Operation::Open && record.stage == framecore::diagnostics::Stage::Unknown) ++workerOpenRecords;
 }
 if (workerOpenRecords != 1 || openAggregate != openCvOpenAggregate + workerOpenRecords) {
     std::cerr << "Diagnostics Open accounting: records=" << observed.recordCount << " nextCursor=" << observed.nextCursor
               << " dropped=" << observed.droppedRecordCount << " Open=" << openAggregate
               << " OpenCvOpen=" << openCvOpenAggregate << " workerOpenRecords=" << workerOpenRecords << '\n';
     for (std::size_t i = 0; i < observed.recordCount; ++i) {
         const auto& record = observed.records[i];
         std::cerr << " record[" << i << "] op=" << static_cast<unsigned>(record.operation)
                   << " stage=" << static_cast<unsigned>(record.stage) << " outcome=" << static_cast<unsigned>(record.outcome)
                   << " request=" << record.requestId << " generation=" << record.sourceGeneration << '\n';
     }
 }
 check(workerOpenRecords == 1, "one worker-level Open lifecycle record is retained");
 check(openAggregate == openCvOpenAggregate + workerOpenRecords, "Open aggregate includes worker Open and backend OpenCV Open stages");
 check(observed.aggregates[static_cast<std::size_t>(framecore::diagnostics::Operation::Read)].count > 0, "Read aggregate recorded");
 check(observed.aggregates[static_cast<std::size_t>(framecore::diagnostics::Operation::Seek)].count == 1, "Seek aggregate recorded");
 check(observed.aggregates[static_cast<std::size_t>(framecore::diagnostics::Operation::Close)].count == 1, "Close aggregate recorded");
 check(openCvOpenAggregate > 0, "OpenCV open stage aggregate recorded");
 check(observed.stageAggregates[static_cast<std::size_t>(framecore::diagnostics::Stage::OpenCvRead)].count > 0, "OpenCV read stage aggregate recorded");
 check(observed.stageAggregates[static_cast<std::size_t>(framecore::diagnostics::Stage::OpenCvSeek)].count > 0, "OpenCV seek stage aggregate recorded");
 check(observed.stageAggregates[static_cast<std::size_t>(framecore::diagnostics::Stage::OpenCvRangeUpdate)].count > 0, "OpenCV range-update stage aggregate recorded");
 check(observed.stageAggregates[static_cast<std::size_t>(framecore::diagnostics::Stage::OpenCvRelease)].count > 0, "OpenCV release stage aggregate recorded");
 check(supervisor.shutdown(std::chrono::seconds(5),std::chrono::seconds(5),error),"worker shutdown and confirmed reap");const auto finalSnapshot=supervisor.lastDiagnosticsSnapshot();check(finalSnapshot.has_value()&&finalSnapshot->recordCount>0&&finalSnapshot->complete,"final shutdown snapshot retained by supervisor");const auto parentSnapshot=supervisor.parentDiagnosticsSnapshot();bool sawSend=false,sawReceive=false,sawGraceful=false,sawReap=false,sawPipe=false;for(std::size_t i=0;i<parentSnapshot.recordCount;++i){const auto stage=parentSnapshot.records[i].stage;sawSend=sawSend||stage==framecore::diagnostics::Stage::ParentPipeSend;sawReceive=sawReceive||stage==framecore::diagnostics::Stage::ParentPipeReceive;sawGraceful=sawGraceful||stage==framecore::diagnostics::Stage::GracefulShutdown;sawReap=sawReap||stage==framecore::diagnostics::Stage::WorkerReap;sawPipe=sawPipe||stage==framecore::diagnostics::Stage::PipeCompletion;}check(sawSend&&sawReceive&&sawGraceful&&sawReap&&sawPipe,"parent transport, graceful shutdown, reap and pipe-completion milestones retained");
 std::error_code ec;std::filesystem::remove(video,ec);check(!ec,"generated video fixture removed");
}
void runFaultCase(const wchar_t*worker,const wchar_t*mode,std::chrono::milliseconds timeout,const char*description,captureipc::MessageType type=captureipc::MessageType::Open,DWORD expectedExitCode=MAXDWORD){
 check(SetEnvironmentVariableW(L"CAPTURE_WORKER_FAULT_MODE",mode)!=0,"fault mode set");captureipc::CaptureProcessSupervisor s;std::string error;
 const bool started=s.start(worker,L"",1024U*1024U,std::chrono::seconds(5),std::chrono::seconds(5),error);
 check(SetEnvironmentVariableW(L"CAPTURE_WORKER_FAULT_MODE",nullptr)!=0,"fault mode cleared");check(started,"fault worker handshake");
 const DWORD workerPid=s.workerProcessId();check(workerPid!=0,"fault worker PID is available");
 HANDLE observedProcess=OpenProcess(SYNCHRONIZE|PROCESS_QUERY_LIMITED_INFORMATION,FALSE,workerPid);
 check(observedProcess!=nullptr,"fault worker process can be observed independently");
 if(std::wstring(mode)==L"disconnect"||std::wstring(mode)==L"pipe-loss")Sleep(150);captureipc::WireMessage response;
 check(!s.request(type,{},timeout,std::chrono::seconds(5),response,error),description);
 check(s.state()==captureipc::CaptureProcessSupervisorState::Failed,"failed worker confirmed reaped");check(!s.lastDiagnosticsSnapshot().has_value(),"forced worker retirement does not fabricate a final child snapshot");
 check(WaitForSingleObject(observedProcess,0)==WAIT_OBJECT_0,"OS process handle is signaled after supervisor reports reaped");
 if(expectedExitCode!=MAXDWORD){DWORD actualExitCode=MAXDWORD;check(GetExitCodeProcess(observedProcess,&actualExitCode)!=0,"fault worker exit code is readable");check(actualExitCode==expectedExitCode,"fault worker exited through the expected path");}
 CloseHandle(observedProcess);
}
}
int wmain(int argc,wchar_t**argv){
 if(argc!=3)return 2;runRecordedWorkerIntegration(argv[1]);
 runFaultCase(argv[2],L"disconnect",std::chrono::seconds(2),"clean child exit after handshake is rejected",captureipc::MessageType::Open,0U);
 runFaultCase(argv[2],L"pipe-loss",std::chrono::seconds(2),"transport loss while child remains alive is rejected",captureipc::MessageType::Open,0xE100U);
 runFaultCase(argv[2],L"abrupt-exit-after-request",std::chrono::seconds(2),"abrupt child-process termination during an outstanding request is detected and reaped",captureipc::MessageType::Open,0xC001U);
 runFaultCase(argv[2],L"unhandled-access-violation",std::chrono::seconds(2),"unhandled worker access violation is detected and reaped",captureipc::MessageType::Open,EXCEPTION_ACCESS_VIOLATION);
 runFaultCase(argv[2],L"delay",std::chrono::milliseconds(150),"delayed worker deadline enforced",captureipc::MessageType::Open,0xE100U);
 runFaultCase(argv[2],L"wrong-id",std::chrono::seconds(2),"wrong request ID rejected");
 runFaultCase(argv[2],L"wrong-type",std::chrono::seconds(2),"wrong response type rejected");
 runFaultCase(argv[2],L"bad-magic",std::chrono::seconds(2),"bad wire magic rejected");
 runFaultCase(argv[2],L"bad-version",std::chrono::seconds(2),"unsupported protocol version rejected");
 runFaultCase(argv[2],L"invalid-type",std::chrono::seconds(2),"unknown message type rejected");
 runFaultCase(argv[2],L"partial-header",std::chrono::seconds(2),"partial header rejected");
 runFaultCase(argv[2],L"partial-payload",std::chrono::seconds(2),"partial payload rejected");
 runFaultCase(argv[2],L"partial-frame",std::chrono::seconds(2),"partial frame rejected",captureipc::MessageType::Read);
 std::cout<<"All CaptureProcessSupervisor tests passed, including Recorded worker IPC and failure cases.\n";return EXIT_SUCCESS;
}
#endif
