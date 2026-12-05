#include "CaptureWorkerProtocol.h"
#include <bit>
#include <limits>
#include <type_traits>
namespace captureipc {
namespace {
template<class T> void appendLE(std::vector<std::byte>& out,T value) {
 static_assert(std::is_integral_v<T>); using U=std::make_unsigned_t<T>;
 const U bits=[&](){if constexpr(std::is_signed_v<T>)return std::bit_cast<U>(value);else return static_cast<U>(value);}();
 for(std::size_t i=0;i<sizeof(T);++i)out.push_back(static_cast<std::byte>((bits>>static_cast<unsigned>(i*8U))&U{0xFF}));
}
template<class T> bool readLE(std::span<const std::byte> in,std::size_t& off,T& value) {
 static_assert(std::is_integral_v<T>); if(off>in.size()||in.size()-off<sizeof(T))return false;
 using U=std::make_unsigned_t<T>; U bits=0;
 for(std::size_t i=0;i<sizeof(T);++i)bits|=static_cast<U>(std::to_integer<U>(in[off+i])<<static_cast<unsigned>(i*8U));
 off+=sizeof(T); if constexpr(std::is_signed_v<T>)value=std::bit_cast<T>(bits);else value=bits; return true;
}
bool knownPixel(PixelFormat f) noexcept{return f==PixelFormat::Bgr24||f==PixelFormat::Bgra32||f==PixelFormat::Gray8;}
std::uint64_t bpp(PixelFormat f) noexcept{switch(f){case PixelFormat::Bgr24:return 3;case PixelFormat::Bgra32:return 4;case PixelFormat::Gray8:return 1;}return 0;}
bool validUtf8Path(const std::string& v) noexcept {
 if(v.empty()||v.size()>MaximumSourcePathBytes)return false;const auto*p=reinterpret_cast<const unsigned char*>(v.data());std::size_t i=0;
 while(i<v.size()){const unsigned char c=p[i++];if(c==0)return false;if(c<=0x7F)continue;unsigned n=0;std::uint32_t cp=0;
 if((c&0xE0)==0xC0){n=1;cp=c&0x1F;if(cp<2)return false;}else if((c&0xF0)==0xE0){n=2;cp=c&0x0F;}else if((c&0xF8)==0xF0){n=3;cp=c&7;}else return false;
 if(v.size()-i<n)return false;for(unsigned k=0;k<n;++k){const auto q=p[i++];if((q&0xC0)!=0x80)return false;cp=(cp<<6)|(q&0x3F);}
 if((n==2&&cp<0x800)||(n==3&&cp<0x10000)||(cp>=0xD800&&cp<=0xDFFF)||cp>0x10FFFF)return false;
 }return true;
}
}
bool isKnownMessageType(MessageType t) noexcept{auto v=static_cast<std::uint16_t>(t);return v>=1&&v<=20;}
bool isZeroNonce(const SessionNonce& n) noexcept{for(auto b:n)if(b!=0)return false;return true;}
ProtocolError encodeMessage(const WireMessage&m,std::size_t max,std::vector<std::byte>&out){
 out.clear();if(!isKnownMessageType(m.type))return ProtocolError::InvalidMessageType;if(m.flags!=0)return ProtocolError::InvalidFlags;
 if(m.requestId==0||isZeroNonce(m.sessionNonce))return ProtocolError::InvalidRequestId;
 if(m.payload.size()>max||m.payload.size()>std::numeric_limits<std::size_t>::max()-WireHeaderSize)return ProtocolError::PayloadTooLarge;
 out.reserve(WireHeaderSize+m.payload.size());appendLE(out,WireMagic);appendLE(out,ProtocolMajor);appendLE(out,ProtocolMinor);
 appendLE(out,static_cast<std::uint16_t>(m.type));appendLE(out,m.flags);appendLE(out,m.requestId);
 for(auto b:m.sessionNonce)out.push_back(static_cast<std::byte>(b));appendLE(out,static_cast<std::uint64_t>(m.payload.size()));
 out.insert(out.end(),m.payload.begin(),m.payload.end());return ProtocolError::None;
}
ProtocolError decodeMessage(std::span<const std::byte>in,std::size_t max,WireMessage&m){
 m={};if(in.size()<WireHeaderSize)return ProtocolError::Truncated;std::size_t o=0;std::uint32_t magic=0;std::uint16_t major=0,minor=0,type=0,flags=0;std::uint64_t req=0,payload=0;
 if(!readLE(in,o,magic)||!readLE(in,o,major)||!readLE(in,o,minor)||!readLE(in,o,type)||!readLE(in,o,flags)||!readLE(in,o,req))return ProtocolError::Truncated;
 SessionNonce nonce{};for(auto&b:nonce)b=std::to_integer<std::uint8_t>(in[o++]);if(!readLE(in,o,payload))return ProtocolError::Truncated;
 if(magic!=WireMagic)return ProtocolError::BadMagic;if(major!=ProtocolMajor||minor!=ProtocolMinor)return ProtocolError::UnsupportedVersion;
 auto mt=static_cast<MessageType>(type);if(!isKnownMessageType(mt))return ProtocolError::InvalidMessageType;if(flags!=0)return ProtocolError::InvalidFlags;
 if(req==0||isZeroNonce(nonce))return ProtocolError::InvalidRequestId;
 if(payload>max||payload>static_cast<std::uint64_t>(std::numeric_limits<std::size_t>::max()))return ProtocolError::PayloadTooLarge;
 if(in.size()-WireHeaderSize!=static_cast<std::size_t>(payload))return ProtocolError::SizeMismatch;
 m.type=mt;m.flags=flags;m.requestId=req;m.sessionNonce=nonce;m.payload.assign(in.begin()+static_cast<std::ptrdiff_t>(WireHeaderSize),in.end());return ProtocolError::None;
}
ProtocolError validateFrameDescriptor(const FrameDescriptor&d,std::uint32_t mw,std::uint32_t mh,std::uint64_t mb){
 if(!d.width||!d.height||!mw||!mh||d.width>mw||d.height>mh||!knownPixel(d.pixelFormat)||d.qpcFrequency<=0||d.capturedQpcTicks<0||!mb)return ProtocolError::InvalidFrameMetadata;
 const auto row=static_cast<std::uint64_t>(d.width)*bpp(d.pixelFormat);if(d.rowStride<row||d.rowStride>std::numeric_limits<std::uint64_t>::max()/d.height)return ProtocolError::InvalidFrameMetadata;
 const auto expected=static_cast<std::uint64_t>(d.rowStride)*d.height;if(d.payloadBytes!=expected||d.payloadBytes>mb)return ProtocolError::InvalidFrameMetadata;
 if(d.mediaTimestampDomain!=MediaTimestampDomain::Unknown&&d.mediaTimestampDomain!=MediaTimestampDomain::MediaTimeline)return ProtocolError::InvalidFrameMetadata;
 if((d.mediaTimestampDomain==MediaTimestampDomain::Unknown&&d.mediaTimestampNanoseconds!=0)||(d.mediaTimestampDomain==MediaTimestampDomain::MediaTimeline&&d.mediaTimestampNanoseconds<0))return ProtocolError::InvalidFrameMetadata;
 return ProtocolError::None;
}
ProtocolError encodeFrameDescriptor(const FrameDescriptor&d,std::vector<std::byte>&out){
 out.clear();out.reserve(FrameDescriptorWireSize);appendLE(out,d.width);appendLE(out,d.height);appendLE(out,d.rowStride);appendLE(out,static_cast<std::uint32_t>(d.pixelFormat));appendLE(out,d.payloadBytes);appendLE(out,d.sourceGeneration);appendLE(out,d.sequence);appendLE(out,d.displayFrameNumber);appendLE(out,d.capturedQpcTicks);appendLE(out,d.qpcFrequency);appendLE(out,d.mediaTimestampNanoseconds);out.push_back(static_cast<std::byte>(d.mediaTimestampDomain));for(int i=0;i<7;++i)out.push_back(std::byte{0});return out.size()==FrameDescriptorWireSize?ProtocolError::None:ProtocolError::InvalidFrameMetadata;
}
ProtocolError decodeFrameDescriptor(std::span<const std::byte>in,FrameDescriptor&d){
 d={};if(in.size()!=FrameDescriptorWireSize)return ProtocolError::SizeMismatch;std::size_t o=0;std::uint32_t pixel=0;
 if(!readLE(in,o,d.width)||!readLE(in,o,d.height)||!readLE(in,o,d.rowStride)||!readLE(in,o,pixel)||!readLE(in,o,d.payloadBytes)||!readLE(in,o,d.sourceGeneration)||!readLE(in,o,d.sequence)||!readLE(in,o,d.displayFrameNumber)||!readLE(in,o,d.capturedQpcTicks)||!readLE(in,o,d.qpcFrequency)||!readLE(in,o,d.mediaTimestampNanoseconds))return ProtocolError::Truncated;
 d.pixelFormat=static_cast<PixelFormat>(pixel);d.mediaTimestampDomain=static_cast<MediaTimestampDomain>(std::to_integer<std::uint8_t>(in[o++]));for(int i=0;i<7;++i)if(in[o++]!=std::byte{0})return ProtocolError::InvalidFrameMetadata;return ProtocolError::None;
}
ProtocolError encodeSourceConfiguration(const SourceConfiguration&c,std::vector<std::byte>&out){
 out.clear();
 const auto validText=[](const std::string&v,std::size_t max,bool allowEmpty){return (allowEmpty&&v.empty())||(!v.empty()&&v.size()<=max&&validUtf8Path(v));};
 bool valid=false;
 switch(c.type){
 case WorkerSourceType::RecordedFile:
  valid=validText(c.filePathUtf8,MaximumSourcePathBytes,false)&&c.webcamSymbolicLinkUtf8.empty()&&c.cameraIndex==-1&&c.cameraBackend==0&&c.windowHandle==0&&c.targetProcessId==0&&c.processCreationTime==0&&c.windowClassUtf8.empty()&&(c.rangeEndNanoseconds==0||c.rangeEndNanoseconds>c.rangeStartNanoseconds);break;
 case WorkerSourceType::WebcamDevice:
  valid=c.filePathUtf8.empty()&&c.rangeStartNanoseconds==0&&c.rangeEndNanoseconds==0&&validText(c.webcamSymbolicLinkUtf8,MaximumDeviceIdBytes,true)&&(!c.webcamSymbolicLinkUtf8.empty()||c.cameraIndex>=0)&&c.windowHandle==0&&c.targetProcessId==0&&c.processCreationTime==0&&c.windowClassUtf8.empty();break;
 case WorkerSourceType::DirectWindow:
  valid=c.filePathUtf8.empty()&&c.rangeStartNanoseconds==0&&c.rangeEndNanoseconds==0&&c.webcamSymbolicLinkUtf8.empty()&&c.cameraIndex==-1&&c.cameraBackend==0&&c.windowHandle!=0&&c.targetProcessId!=0&&c.processCreationTime!=0&&validText(c.windowClassUtf8,MaximumWindowClassBytes,false);break;
 default:break;
 }
 if(!valid)return ProtocolError::InvalidSourceConfiguration;
 out.reserve(SourceConfigurationHeaderWireSize+c.filePathUtf8.size()+c.webcamSymbolicLinkUtf8.size()+c.windowClassUtf8.size());
 appendLE(out,std::uint16_t{3});appendLE(out,static_cast<std::uint16_t>(c.type));appendLE(out,c.rangeStartNanoseconds);appendLE(out,c.rangeEndNanoseconds);
 appendLE(out,c.cameraIndex);appendLE(out,c.cameraBackend);appendLE(out,c.windowHandle);appendLE(out,c.targetProcessId);appendLE(out,c.processCreationTime);
 appendLE(out,static_cast<std::uint32_t>(c.filePathUtf8.size()));appendLE(out,static_cast<std::uint32_t>(c.webcamSymbolicLinkUtf8.size()));appendLE(out,static_cast<std::uint32_t>(c.windowClassUtf8.size()));
 for(unsigned char ch:c.filePathUtf8)out.push_back(static_cast<std::byte>(ch));
 for(unsigned char ch:c.webcamSymbolicLinkUtf8)out.push_back(static_cast<std::byte>(ch));
 for(unsigned char ch:c.windowClassUtf8)out.push_back(static_cast<std::byte>(ch));
 return ProtocolError::None;
}
ProtocolError decodeSourceConfiguration(std::span<const std::byte>in,SourceConfiguration&c){
 c={};if(in.size()<SourceConfigurationHeaderWireSize||in.size()>SourceConfigurationHeaderWireSize+MaximumSourcePathBytes+MaximumDeviceIdBytes+MaximumWindowClassBytes)return ProtocolError::InvalidSourceConfiguration;
 std::size_t o=0;std::uint16_t version=0,type=0;std::uint32_t fileBytes=0,deviceBytes=0,classBytes=0;
 if(!readLE(in,o,version)||!readLE(in,o,type)||!readLE(in,o,c.rangeStartNanoseconds)||!readLE(in,o,c.rangeEndNanoseconds)||!readLE(in,o,c.cameraIndex)||!readLE(in,o,c.cameraBackend)||!readLE(in,o,c.windowHandle)||!readLE(in,o,c.targetProcessId)||!readLE(in,o,c.processCreationTime)||!readLE(in,o,fileBytes)||!readLE(in,o,deviceBytes)||!readLE(in,o,classBytes)||version!=3)return ProtocolError::InvalidSourceConfiguration;
 const std::uint64_t total=static_cast<std::uint64_t>(fileBytes)+deviceBytes+classBytes;
 if(total!=in.size()-o||fileBytes>MaximumSourcePathBytes||deviceBytes>MaximumDeviceIdBytes||classBytes>MaximumWindowClassBytes)return ProtocolError::InvalidSourceConfiguration;
 c.type=static_cast<WorkerSourceType>(type);
 c.filePathUtf8.assign(reinterpret_cast<const char*>(in.data()+o),fileBytes);o+=fileBytes;
 c.webcamSymbolicLinkUtf8.assign(reinterpret_cast<const char*>(in.data()+o),deviceBytes);o+=deviceBytes;
 c.windowClassUtf8.assign(reinterpret_cast<const char*>(in.data()+o),classBytes);
 std::vector<std::byte>validated;if(encodeSourceConfiguration(c,validated)!=ProtocolError::None){c={};return ProtocolError::InvalidSourceConfiguration;}
 return ProtocolError::None;
}
ProtocolError encodeSourceMetadata(const SourceMetadata&m,std::vector<std::byte>&out){
 out.clear();if((m.width==0)!=(m.height==0)||!m.sourceGeneration)return ProtocolError::InvalidFrameMetadata;
 appendLE(out,m.width);appendLE(out,m.height);appendLE(out,m.frameCount);appendLE(out,m.fpsMicro);appendLE(out,m.durationNanoseconds);appendLE(out,m.sourceGeneration);
 return out.size()==SourceMetadataWireSize?ProtocolError::None:ProtocolError::InvalidFrameMetadata;
}
ProtocolError decodeSourceMetadata(std::span<const std::byte>in,SourceMetadata&m){
 m={};if(in.size()!=SourceMetadataWireSize)return ProtocolError::SizeMismatch;std::size_t o=0;
 if(!readLE(in,o,m.width)||!readLE(in,o,m.height)||!readLE(in,o,m.frameCount)||!readLE(in,o,m.fpsMicro)||!readLE(in,o,m.durationNanoseconds)||!readLE(in,o,m.sourceGeneration))return ProtocolError::Truncated;
 if((m.width==0)!=(m.height==0)||!m.sourceGeneration)return ProtocolError::InvalidFrameMetadata;
 return ProtocolError::None;
}
ProtocolError encodeSeekRequest(const SeekRequest&s,std::vector<std::byte>&out){
 out.clear();if(!s.rangeEndNanoseconds||s.rangeEndNanoseconds<=s.rangeStartNanoseconds||s.targetNanoseconds<s.rangeStartNanoseconds||s.targetNanoseconds>=s.rangeEndNanoseconds)return ProtocolError::InvalidSourceConfiguration;
 appendLE(out,s.targetNanoseconds);appendLE(out,s.rangeStartNanoseconds);appendLE(out,s.rangeEndNanoseconds);
 return out.size()==SeekRequestWireSize?ProtocolError::None:ProtocolError::InvalidSourceConfiguration;
}
ProtocolError decodeSeekRequest(std::span<const std::byte>in,SeekRequest&s){
 s={};if(in.size()!=SeekRequestWireSize)return ProtocolError::SizeMismatch;std::size_t o=0;
 if(!readLE(in,o,s.targetNanoseconds)||!readLE(in,o,s.rangeStartNanoseconds)||!readLE(in,o,s.rangeEndNanoseconds))return ProtocolError::Truncated;
 if(!s.rangeEndNanoseconds||s.rangeEndNanoseconds<=s.rangeStartNanoseconds||s.targetNanoseconds<s.rangeStartNanoseconds||s.targetNanoseconds>=s.rangeEndNanoseconds)return ProtocolError::InvalidSourceConfiguration;
 return ProtocolError::None;
}

ProtocolError encodeHandshakeDescriptor(const HandshakeDescriptor& value,std::vector<std::byte>& out)
{
 out.clear();
 if(value.diagnosticsSchemaVersion!=framecore::diagnostics::SchemaVersion ||
    value.maximumSnapshotBytes==0 ||
    value.maximumSnapshotBytes>framecore::diagnostics::MaximumSnapshotBytes || value.flags>1U)
  return ProtocolError::InvalidSourceConfiguration;
 appendLE(out,value.diagnosticsSchemaVersion);appendLE(out,value.maximumSnapshotBytes);appendLE(out,value.flags);
 return ProtocolError::None;
}
ProtocolError decodeHandshakeDescriptor(std::span<const std::byte> in,HandshakeDescriptor& value)
{
 value={};if(in.size()!=12)return ProtocolError::SizeMismatch;std::size_t offset=0;
 if(!readLE(in,offset,value.diagnosticsSchemaVersion)||!readLE(in,offset,value.maximumSnapshotBytes)||!readLE(in,offset,value.flags))
  return ProtocolError::Truncated;
 std::vector<std::byte> validated;
 return encodeHandshakeDescriptor(value,validated);
}
ProtocolError encodeDiagnosticsSnapshot(const framecore::diagnostics::Snapshot& snapshot,std::vector<std::byte>& out)
{
 using namespace framecore::diagnostics;
 out.clear();
 if(snapshot.recordCount>LifecycleCapacity)return ProtocolError::PayloadTooLarge;
 if(snapshot.droppedRecordCount>0&&snapshot.complete)return ProtocolError::InvalidFrameMetadata;
 constexpr std::size_t HeaderBytes=28,AggregateBytes=104,RecordBytes=80;
 const auto total=HeaderBytes+50U*AggregateBytes+snapshot.recordCount*RecordBytes;
 if(total>MaximumSnapshotBytes)return ProtocolError::PayloadTooLarge;
 out.reserve(total);appendLE(out,SchemaVersion);appendLE(out,snapshot.nextCursor);
 appendLE(out,snapshot.droppedRecordCount);appendLE(out,static_cast<std::uint32_t>(snapshot.recordCount));
 out.push_back(static_cast<std::byte>(snapshot.complete?1:0));
 for(int i=0;i<3;++i)out.push_back(std::byte{0});
 for(const auto& a:snapshot.aggregates){appendLE(out,a.count);appendLE(out,a.lastDurationTicks);appendLE(out,a.maximumDurationTicks);for(auto n:a.outcomes)appendLE(out,n);}
 for(const auto& a:snapshot.stageAggregates){appendLE(out,a.count);appendLE(out,a.lastDurationTicks);appendLE(out,a.maximumDurationTicks);for(auto n:a.outcomes)appendLE(out,n);}
 std::uint64_t previous=0;
 for(std::size_t i=0;i<snapshot.recordCount;++i){
  const auto&r=snapshot.records[i];
  if(!r.cursor||r.cursor<=previous||r.cursor>snapshot.nextCursor||
     static_cast<unsigned>(r.backend)>3||static_cast<unsigned>(r.operation)>10||
     static_cast<unsigned>(r.stage)>38||static_cast<unsigned>(r.outcome)>9||
     static_cast<unsigned>(r.cancellation)>7)return ProtocolError::InvalidFrameMetadata;
  previous=r.cursor;
  appendLE(out,r.cursor);appendLE(out,r.operationId);appendLE(out,r.requestId);
  appendLE(out,r.sourceGeneration);appendLE(out,r.startTicks);appendLE(out,r.endTicks);
  appendLE(out,r.qpcFrequency);
  out.push_back(static_cast<std::byte>(r.backend));out.push_back(static_cast<std::byte>(r.operation));
  out.push_back(static_cast<std::byte>(r.stage));out.push_back(static_cast<std::byte>(r.outcome));
  out.push_back(static_cast<std::byte>(r.cancellation));appendLE(out,r.nativeStatus);
  appendLE(out,r.clockDomain);for(int k=0;k<7;++k)out.push_back(std::byte{0});
 }
 return out.size()==total?ProtocolError::None:ProtocolError::SizeMismatch;
}
ProtocolError decodeDiagnosticsSnapshot(std::span<const std::byte> in,framecore::diagnostics::Snapshot& snapshot)
{
 using namespace framecore::diagnostics;
 snapshot={};constexpr std::size_t HeaderBytes=28,AggregateBytes=104,RecordBytes=80;
 if(in.size()<HeaderBytes+50U*AggregateBytes||in.size()>MaximumSnapshotBytes)return ProtocolError::PayloadTooLarge;
 std::size_t offset=0;std::uint32_t schema=0,count=0;
 if(!readLE(in,offset,schema)||!readLE(in,offset,snapshot.nextCursor)||
    !readLE(in,offset,snapshot.droppedRecordCount)||!readLE(in,offset,count))
  return ProtocolError::Truncated;
 if(schema!=SchemaVersion||count>LifecycleCapacity||in.size()!=HeaderBytes+50U*AggregateBytes+static_cast<std::size_t>(count)*RecordBytes)
  return ProtocolError::SizeMismatch;
 const auto complete=std::to_integer<std::uint8_t>(in[offset++]);
 if(complete>1)return ProtocolError::InvalidFrameMetadata;
 snapshot.complete=complete!=0;
 for(int i=0;i<3;++i)if(in[offset++]!=std::byte{0})return ProtocolError::InvalidFrameMetadata;
 for(auto& a:snapshot.aggregates){if(!readLE(in,offset,a.count)||!readLE(in,offset,a.lastDurationTicks)||!readLE(in,offset,a.maximumDurationTicks))return ProtocolError::Truncated;for(auto& n:a.outcomes)if(!readLE(in,offset,n))return ProtocolError::Truncated;}
 for(auto& a:snapshot.stageAggregates){if(!readLE(in,offset,a.count)||!readLE(in,offset,a.lastDurationTicks)||!readLE(in,offset,a.maximumDurationTicks))return ProtocolError::Truncated;for(auto& n:a.outcomes)if(!readLE(in,offset,n))return ProtocolError::Truncated;}
 if(snapshot.droppedRecordCount>0&&snapshot.complete)return ProtocolError::InvalidFrameMetadata;
 snapshot.recordCount=count;std::uint64_t previous=0;
 for(std::size_t i=0;i<count;++i){
  auto&r=snapshot.records[i];std::uint8_t backend=0,operation=0,stage=0,outcome=0,cancellation=0;
  if(!readLE(in,offset,r.cursor)||!readLE(in,offset,r.operationId)||!readLE(in,offset,r.requestId)||
     !readLE(in,offset,r.sourceGeneration)||!readLE(in,offset,r.startTicks)||!readLE(in,offset,r.endTicks)||
     !readLE(in,offset,r.qpcFrequency))return ProtocolError::Truncated;
  backend=std::to_integer<std::uint8_t>(in[offset++]);operation=std::to_integer<std::uint8_t>(in[offset++]);
  stage=std::to_integer<std::uint8_t>(in[offset++]);outcome=std::to_integer<std::uint8_t>(in[offset++]);
  cancellation=std::to_integer<std::uint8_t>(in[offset++]);
  if(!readLE(in,offset,r.nativeStatus)||!readLE(in,offset,r.clockDomain))return ProtocolError::Truncated;
  for(int k=0;k<7;++k)if(in[offset++]!=std::byte{0})return ProtocolError::InvalidFrameMetadata;
  if(!r.cursor||r.cursor<=previous||r.cursor>snapshot.nextCursor||backend>3||operation>10||
     stage>38||outcome>9||cancellation>7)return ProtocolError::InvalidFrameMetadata;
  previous=r.cursor;r.backend=static_cast<Backend>(backend);r.operation=static_cast<Operation>(operation);
  r.stage=static_cast<Stage>(stage);r.outcome=static_cast<Outcome>(outcome);
  r.cancellation=static_cast<Cancellation>(cancellation);
 }
 return ProtocolError::None;
}
} // namespace captureipc
