#include "WindowsNamedPipe.h"
#include "WindowsWorkerProcess.h"
#ifdef _WIN32
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>
namespace {
constexpr std::size_t MaximumPayloadBytes=64U*1024U;
void check(bool v,const char*m){if(!v){std::cerr<<"FAILED: "<<m<<'\n';std::exit(EXIT_FAILURE);}}
std::uint32_t readUint32(const std::vector<std::byte>&p){if(p.size()<4)return 0;std::uint32_t v=0;for(unsigned i=0;i<4;++i)v|=static_cast<std::uint32_t>(std::to_integer<unsigned char>(p[i]))<<(i*8U);return v;}
void runWorkerSession(const std::wstring&path){
 std::string error;std::wstring pipeName;captureipc::SessionNonce nonce{};
 check(captureipc::WindowsNamedPipe::makeUniquePipeName(pipeName,error),"worker endpoint generated");check(captureipc::WindowsNamedPipe::makeSessionNonce(nonce,error),"session nonce generated");
 captureipc::WindowsNamedPipe pipe;check(pipe.createServer(pipeName,error),"restricted endpoint created");captureipc::WindowsWorkerProcess worker;
 check(worker.launch(path,{L"--pipe",pipeName},L"",error),"worker launched");check(pipe.accept(std::chrono::seconds(5),error),"worker connected");
 captureipc::WireMessage hello;hello.type=captureipc::MessageType::Hello;hello.requestId=1;hello.sessionNonce=nonce;
 check(captureipc::encodeProtocolVersionPayload(hello.payload,true)==captureipc::ProtocolError::None,"protocol version payload encoded");
 check(pipe.send(hello,MaximumPayloadBytes,std::chrono::seconds(5),error),"Hello sent");
 captureipc::WireMessage ack;check(pipe.receive(ack,MaximumPayloadBytes,std::chrono::seconds(5),error),"HelloAck received");
 std::uint16_t ackMajor=0,ackMinor=0;bool ackDiagnosticsEnabled=false;
 check(ack.type==captureipc::MessageType::HelloAck&&ack.requestId==1&&ack.sessionNonce==nonce&&
       captureipc::decodeProtocolVersionPayload(ack.payload,ackMajor,ackMinor,ackDiagnosticsEnabled)==captureipc::ProtocolError::None&&
       ackMajor==captureipc::ProtocolMajor&&ackMinor==captureipc::ProtocolMinor&&ackDiagnosticsEnabled,
       "HelloAck correlates session and confirms exact protocol version");
 captureipc::WireMessage open;open.type=captureipc::MessageType::Open;open.requestId=2;open.sessionNonce=nonce;check(pipe.send(open,MaximumPayloadBytes,std::chrono::seconds(5),error),"malformed Open sent");
 captureipc::WireMessage response;check(pipe.receive(response,MaximumPayloadBytes,std::chrono::seconds(5),error),"invalid-config response received");
 check(response.type==captureipc::MessageType::Error&&response.requestId==2&&response.sessionNonce==nonce,"malformed Open response correlated");
 check(readUint32(response.payload)==static_cast<std::uint32_t>(captureipc::WorkerErrorCode::InvalidSourceConfiguration),"malformed Open reports InvalidSourceConfiguration");
 captureipc::WireMessage diagnostics;diagnostics.type=captureipc::MessageType::DiagnosticsSnapshot;diagnostics.requestId=3;diagnostics.sessionNonce=nonce;
 check(captureipc::encodeDiagnosticsCursor(0,diagnostics.payload)==captureipc::ProtocolError::None,"diagnostics cursor encoded");
 check(pipe.send(diagnostics,MaximumPayloadBytes,std::chrono::seconds(5),error),"diagnostics request sent");
 captureipc::WireMessage diagnosticsResponse;check(pipe.receive(diagnosticsResponse,MaximumPayloadBytes,std::chrono::seconds(5),error),"diagnostics response received");
 captureipc::DiagnosticSnapshot liveSnapshot;
 check(diagnosticsResponse.type==captureipc::MessageType::DiagnosticsSnapshotResult&&diagnosticsResponse.requestId==3&&
       captureipc::decodeDiagnosticsSnapshot(diagnosticsResponse.payload,liveSnapshot)==captureipc::ProtocolError::None&&
       liveSnapshot.aggregates[static_cast<std::size_t>(captureipc::DiagnosticOperation::Open)].count==1,
       "opt-in worker snapshot reports the malformed Open lifecycle event");
 captureipc::WireMessage stop;stop.type=captureipc::MessageType::Shutdown;stop.requestId=4;stop.sessionNonce=nonce;check(pipe.send(stop,MaximumPayloadBytes,std::chrono::seconds(5),error),"Shutdown sent");
 captureipc::WireMessage shutdownResult;check(pipe.receive(shutdownResult,MaximumPayloadBytes,std::chrono::seconds(5),error),"ShutdownResult received");
 captureipc::DiagnosticSnapshot finalSnapshot;
 check(shutdownResult.type==captureipc::MessageType::ShutdownResult&&shutdownResult.requestId==4&&
       captureipc::decodeDiagnosticsSnapshot(shutdownResult.payload,finalSnapshot)==captureipc::ProtocolError::None&&
       finalSnapshot.aggregates[static_cast<std::size_t>(captureipc::DiagnosticOperation::Shutdown)].count==1,
       "ShutdownResult carries the bounded final shutdown event");
 check(worker.waitForExit(std::chrono::seconds(5),nullptr,error),"worker exited");check(worker.state()==captureipc::WorkerProcessState::Reaped,"worker confirmed reaped");pipe.closeAfterPeerExit();
}
void runWrongHandshake(const std::wstring&path){
 std::string error;std::wstring name;captureipc::SessionNonce nonce{};check(captureipc::WindowsNamedPipe::makeUniquePipeName(name,error),"negative endpoint generated");check(captureipc::WindowsNamedPipe::makeSessionNonce(nonce,error),"negative nonce generated");
 captureipc::WindowsNamedPipe pipe;check(pipe.createServer(name,error),"negative endpoint created");captureipc::WindowsWorkerProcess worker;check(worker.launch(path,{L"--pipe",name},L"",error),"worker launched for negative handshake");check(pipe.accept(std::chrono::seconds(5),error),"worker connected for negative handshake");
 captureipc::WireMessage invalid;invalid.type=captureipc::MessageType::Status;invalid.requestId=1;invalid.sessionNonce=nonce;check(pipe.send(invalid,MaximumPayloadBytes,std::chrono::seconds(5),error),"non-Hello sent");
 DWORD code=0;check(worker.waitForExit(std::chrono::seconds(5),&code,error),"invalid handshake rejected");check(code==12,"worker returns expected invalid-Hello exit code");pipe.closeAfterPeerExit();
}
}
int wmain(int argc,wchar_t**argv){if(argc!=2)return 2;runWorkerSession(argv[1]);runWrongHandshake(argv[1]);std::cout<<"All production InputSourceWorker host tests passed.\n";return EXIT_SUCCESS;}
#endif
