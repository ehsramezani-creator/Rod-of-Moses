#include "CaptureWorkerSourceFactory.h"
#include <cstdlib>
#include <iostream>
#include <vector>
namespace {void check(bool v,const char*m){if(!v){std::cerr<<"FAILED: "<<m<<'\n';std::exit(EXIT_FAILURE);}}}
int main(){
 captureipc::SourceConfiguration c;c.type=captureipc::WorkerSourceType::RecordedFile;c.filePathUtf8="fixture/sample.avi";std::vector<std::byte> wire;
 check(captureipc::encodeSourceConfiguration(c,wire)==captureipc::ProtocolError::None,"Recorded configuration encodes");
 captureipc::SourceConfiguration decoded;check(captureipc::decodeSourceConfiguration(wire,decoded)==captureipc::ProtocolError::None,"configuration decodes");
 check(decoded.type==c.type&&decoded.filePathUtf8==c.filePathUtf8,"source type and UTF-8 path round-trip");
 std::string error;auto source=captureipc::createWorkerFrameSource(decoded,error);check(source!=nullptr,"factory creates Recorded backend");check(source->name()=="Recorded","factory returns RecordedFrameSource");
 auto malformed=wire;malformed[0]=std::byte{3};check(captureipc::decodeSourceConfiguration(malformed,decoded)==captureipc::ProtocolError::InvalidSourceConfiguration,"unsupported schema version rejected");
 c.filePathUtf8.clear();check(captureipc::encodeSourceConfiguration(c,wire)==captureipc::ProtocolError::InvalidSourceConfiguration,"empty path rejected");
 c.filePathUtf8=std::string("bad\0path",8);check(captureipc::encodeSourceConfiguration(c,wire)==captureipc::ProtocolError::InvalidSourceConfiguration,"embedded NUL rejected");
 c.filePathUtf8="fixture/sample.avi";c.type=static_cast<captureipc::WorkerSourceType>(99);check(captureipc::encodeSourceConfiguration(c,wire)==captureipc::ProtocolError::InvalidSourceConfiguration,"unknown source type rejected");
 c.type=captureipc::WorkerSourceType::RecordedFile;c.filePathUtf8.assign(captureipc::MaximumSourcePathBytes+1,'x');check(captureipc::encodeSourceConfiguration(c,wire)==captureipc::ProtocolError::InvalidSourceConfiguration,"oversized path rejected");
 std::cout<<"All CaptureWorkerSourceFactory tests passed.\n";return EXIT_SUCCESS;
}
