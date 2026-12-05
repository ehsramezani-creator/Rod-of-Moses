#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "CaptureWorkerSourceFactory.h"
#include "RecordedFrameSource.h"
#include "WebcamFrameSource.h"
#include <utility>
#ifdef _WIN32
#include "DirectFrameSource.h"
#include <Windows.h>
#include <limits>
#endif
namespace captureipc {
std::unique_ptr<framecore::IFrameSource> createWorkerFrameSource(const SourceConfiguration& c,std::string& error){
 error.clear();std::vector<std::byte>validated;
 if(encodeSourceConfiguration(c,validated)!=ProtocolError::None){error="Unsupported or invalid worker source configuration.";return {};}
 switch(c.type){
 case WorkerSourceType::RecordedFile:return std::make_unique<recorded::RecordedFrameSource>(c.filePathUtf8);
 case WorkerSourceType::WebcamDevice:{
  WebcamCapture::CameraInfo camera;camera.index=c.cameraIndex;camera.backend=c.cameraBackend;camera.backendName="Worker-selected backend";camera.displayName="Webcam";camera.symbolicLink=c.webcamSymbolicLinkUtf8;
  std::optional<framecore::WebcamPerspectiveCalibrationV1> calibration;
  if(c.webcamCalibration){
   framecore::WebcamPerspectiveCalibrationV1 value;
   value.version=c.webcamCalibration->version;value.sourceWidth=c.webcamCalibration->sourceWidth;
   value.sourceHeight=c.webcamCalibration->sourceHeight;value.revision=c.webcamCalibration->revision;
   value.corners=c.webcamCalibration->corners;
   if(!value.isValid()){error="Webcam perspective calibration is invalid.";return {};}
   calibration=value;
  }
  return std::make_unique<framecore::WebcamFrameSource>(std::move(camera),std::move(calibration));
 }
 case WorkerSourceType::DirectWindow:
#ifdef _WIN32
  if(c.windowHandle>static_cast<std::uint64_t>((std::numeric_limits<std::uintptr_t>::max)())){error="Direct HWND value exceeds worker pointer width.";return {};}
  return std::make_unique<framecore::DirectFrameSource>(reinterpret_cast<HWND>(static_cast<std::uintptr_t>(c.windowHandle)));
#else
  error="Direct window capture is available only on Windows.";return {};
#endif
 default:error="Unknown worker source type.";return {};
 }
}
#ifdef _WIN32
bool validateDirectWindowIdentity(const SourceConfiguration&c) noexcept{
 if(c.type!=WorkerSourceType::DirectWindow||c.windowHandle>static_cast<std::uint64_t>((std::numeric_limits<std::uintptr_t>::max)()))return false;
 const HWND window=reinterpret_cast<HWND>(static_cast<std::uintptr_t>(c.windowHandle));if(!window||!IsWindow(window))return false;
 DWORD processId=0;GetWindowThreadProcessId(window,&processId);if(!processId||processId!=c.targetProcessId)return false;
 HANDLE process=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,FALSE,processId);if(!process)return false;
 FILETIME created{},exited{},kernel{},user{};const BOOL ok=GetProcessTimes(process,&created,&exited,&kernel,&user);CloseHandle(process);if(!ok)return false;
 const std::uint64_t creation=(static_cast<std::uint64_t>(created.dwHighDateTime)<<32U)|created.dwLowDateTime;if(creation!=c.processCreationTime)return false;
 wchar_t cls[512]{};const int n=GetClassNameW(window,cls,512);if(n<=0)return false;
 const int bytes=WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,cls,n,nullptr,0,nullptr,nullptr);if(bytes<=0)return false;
 std::string actual(static_cast<std::size_t>(bytes),'\0');return WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,cls,n,actual.data(),bytes,nullptr,nullptr)==bytes&&actual==c.windowClassUtf8;
}
#endif
}
