#include "CaptureWorkerSourceFactory.h"
#include "RecordedFrameSource.h"
namespace captureipc {
std::unique_ptr<framecore::IFrameSource> createWorkerFrameSource(const SourceConfiguration& c,std::string& error){
 error.clear();std::vector<std::byte> validated;if(encodeSourceConfiguration(c,validated)!=ProtocolError::None){error="Unsupported or invalid worker source configuration.";return {};}
 return std::make_unique<recorded::RecordedFrameSource>(c.filePathUtf8);
}
}
