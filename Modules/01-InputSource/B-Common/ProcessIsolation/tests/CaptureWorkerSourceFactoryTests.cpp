#include "CaptureWorkerSourceFactory.h"
#include "WebcamFrameSource.h"
#ifdef _WIN32
#include "DirectFrameSource.h"
#endif
#include <cstdlib>
#include <iostream>
#include <vector>
namespace {void check(bool v,const char*m){if(!v){std::cerr<<"FAILED: "<<m<<'\n';std::exit(EXIT_FAILURE);}}}
int main(){
 std::string error;std::vector<std::byte>wire;
 captureipc::SourceConfiguration c;c.type=captureipc::WorkerSourceType::RecordedFile;c.filePathUtf8="fixture/sample.avi";
 check(captureipc::encodeSourceConfiguration(c,wire)==captureipc::ProtocolError::None,"Recorded configuration encodes");
 auto recorded=captureipc::createWorkerFrameSource(c,error);check(recorded!=nullptr,"factory creates Recorded backend");check(recorded->name()=="Recorded","factory returns RecordedFrameSource");
 captureipc::SourceConfiguration webcam;webcam.type=captureipc::WorkerSourceType::WebcamDevice;webcam.webcamSymbolicLinkUtf8="mf-device-symbolic-link";webcam.cameraBackend=1400;
 check(captureipc::encodeSourceConfiguration(webcam,wire)==captureipc::ProtocolError::None,"stable Webcam config accepted");
 auto camera=captureipc::createWorkerFrameSource(webcam,error);check(camera!=nullptr,"factory creates Webcam backend");check(camera->name()=="Webcam","factory returns WebcamFrameSource");
 webcam.webcamSymbolicLinkUtf8.clear();webcam.cameraIndex=2;check(captureipc::encodeSourceConfiguration(webcam,wire)==captureipc::ProtocolError::None,"unstable index Webcam config accepted");
#ifdef _WIN32
 captureipc::SourceConfiguration direct;direct.type=captureipc::WorkerSourceType::DirectWindow;direct.windowHandle=0x1234;direct.targetProcessId=42;direct.processCreationTime=987654;direct.windowClassUtf8="TestWindowClass";
 check(captureipc::encodeSourceConfiguration(direct,wire)==captureipc::ProtocolError::None,"Direct config accepted");
 auto window=captureipc::createWorkerFrameSource(direct,error);check(window!=nullptr,"factory creates Direct backend");check(window->name()=="Direct","factory returns DirectFrameSource");
#endif
 c.filePathUtf8.clear();c.type=captureipc::WorkerSourceType::RecordedFile;check(captureipc::encodeSourceConfiguration(c,wire)==captureipc::ProtocolError::InvalidSourceConfiguration,"empty Recorded path rejected");
 c.filePathUtf8=std::string("bad") + char(0) + "path";check(captureipc::encodeSourceConfiguration(c,wire)==captureipc::ProtocolError::InvalidSourceConfiguration,"embedded NUL rejected");
 c.filePathUtf8="fixture/sample.avi";c.type=static_cast<captureipc::WorkerSourceType>(99);check(captureipc::encodeSourceConfiguration(c,wire)==captureipc::ProtocolError::InvalidSourceConfiguration,"unknown source type rejected");
 std::cout<<"All CaptureWorkerSourceFactory tests passed.\n";return EXIT_SUCCESS;
}
