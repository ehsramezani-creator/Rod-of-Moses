#include "CaptureWorkerSourceFactory.h"
#include "RecordedFrameSource.h"
namespace captureipc {
std::unique_ptr<framecore::IFrameSource> createWorkerFrameSource(const SourceConfiguration& c,std::string& error){
 error.clear();if(c.type!=WorkerSourceType::RecordedFile||c.filePathUtf8.empty()||c.filePathUtf8.size()>MaximumSourcePathBytes||c.filePathUtf8.find('\0')!=std::string::npos){error="Unsupported or invalid worker source configuration.";return {};}
 return std::make_unique<recorded::RecordedFrameSource>(c.filePathUtf8);
}
}
