#include "CaptureWorkerProtocol.h"
#include <bit>
#include <cmath>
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
void appendDouble(std::vector<std::byte>& out,double value)
{
 appendLE(out,std::bit_cast<std::uint64_t>(value));
}
bool readDouble(std::span<const std::byte> in,std::size_t& off,double& value)
{
 std::uint64_t bits=0;if(!readLE(in,off,bits))return false;
 value=std::bit_cast<double>(bits);return true;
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
ProtocolError encodeProtocolVersionPayload(std::vector<std::byte>& out,bool diagnosticsEnabled)
{
 out.clear();appendLE(out,ProtocolMajor);appendLE(out,ProtocolMinor);
 appendLE(out,static_cast<std::uint32_t>(diagnosticsEnabled?1:0));
 return out.size()==ProtocolVersionPayloadWireSize?ProtocolError::None:ProtocolError::SizeMismatch;
}
ProtocolError decodeProtocolVersionPayload(std::span<const std::byte> in,std::uint16_t& major,std::uint16_t& minor,bool& diagnosticsEnabled)
{
 major=0;minor=0;diagnosticsEnabled=false;if(in.size()!=ProtocolVersionPayloadWireSize)return ProtocolError::SizeMismatch;
 std::size_t offset=0;std::uint32_t flags=0;
 if(!readLE(in,offset,major)||!readLE(in,offset,minor)||!readLE(in,offset,flags))return ProtocolError::Truncated;
 if(flags>1)return ProtocolError::InvalidFlags;
 diagnosticsEnabled=flags==1;
 return ProtocolError::None;
}
ProtocolError encodeDiagnosticsCursor(std::uint64_t cursor,std::vector<std::byte>& out)
{
 out.clear();appendLE(out,cursor);
 return out.size()==DiagnosticsCursorWireSize?ProtocolError::None:ProtocolError::SizeMismatch;
}
ProtocolError decodeDiagnosticsCursor(std::span<const std::byte> in,std::uint64_t& cursor)
{
 cursor=0;if(in.size()!=DiagnosticsCursorWireSize)return ProtocolError::SizeMismatch;
 std::size_t offset=0;
 return readLE(in,offset,cursor)?ProtocolError::None:ProtocolError::Truncated;
}
namespace
{
constexpr std::size_t DiagnosticAggregateWireSize=128;
constexpr std::size_t DiagnosticRecordWireSize=72;
constexpr std::size_t DiagnosticSnapshotHeaderWireSize=48;
bool validDiagnosticSnapshot(const DiagnosticSnapshot& snapshot) noexcept
{
 if(snapshot.schemaVersion!=DiagnosticsSchemaVersion||snapshot.sourceType>3||
    snapshot.backend>=DiagnosticBackend::Count||snapshot.flags&~1U||
    snapshot.recordCount>DiagnosticsRingCapacity)
  return false;
 for(const auto& aggregate:snapshot.aggregates)
 {
  std::uint64_t total=0;
  for(const auto count:aggregate.outcomeCounts)
  {
   if(count>std::numeric_limits<std::uint64_t>::max()-total)return false;
   total+=count;
  }
  if(total!=aggregate.count)return false;
 }
 std::uint64_t previous=0;
 for(std::uint32_t i=0;i<snapshot.recordCount;++i)
 {
  const auto& record=snapshot.records[i];
  if(record.cursor==0||record.cursor<=previous||record.cursor>snapshot.nextCursor||
     static_cast<std::size_t>(record.operation)>=DiagnosticsOperationCount||
     static_cast<std::size_t>(record.outcome)>=DiagnosticsOutcomeCount||
     static_cast<std::size_t>(record.cancellation)>=DiagnosticsCancellationCount||
     (record.endQpcTicks&&record.endQpcTicks<record.startQpcTicks))
   return false;
  previous=record.cursor;
 }
 return true;
}
}
ProtocolError encodeDiagnosticsSnapshot(const DiagnosticSnapshot& snapshot,std::vector<std::byte>& out)
{
 out.clear();
 if(!validDiagnosticSnapshot(snapshot))return ProtocolError::InvalidFrameMetadata;
 out.reserve(DiagnosticSnapshotHeaderWireSize+
             DiagnosticsOperationCount*DiagnosticAggregateWireSize+
             static_cast<std::size_t>(snapshot.recordCount)*DiagnosticRecordWireSize);
 appendLE(out,snapshot.schemaVersion);appendLE(out,snapshot.sourceType);
 appendLE(out,static_cast<std::uint16_t>(snapshot.backend));
 appendLE(out,snapshot.sourceGeneration);appendLE(out,snapshot.nextCursor);
 appendLE(out,snapshot.droppedRecordCount);appendLE(out,snapshot.qpcFrequency);
 appendLE(out,snapshot.flags);appendLE(out,snapshot.recordCount);
 for(const auto& aggregate:snapshot.aggregates)
 {
  appendLE(out,aggregate.count);appendLE(out,aggregate.totalDurationNanoseconds);
  appendLE(out,aggregate.maximumDurationNanoseconds);appendLE(out,aggregate.lastDurationNanoseconds);
  for(const auto count:aggregate.outcomeCounts)appendLE(out,count);
 }
 for(std::uint32_t i=0;i<snapshot.recordCount;++i)
 {
  const auto& record=snapshot.records[i];
  appendLE(out,record.cursor);appendLE(out,record.operationId);appendLE(out,record.requestId);
  appendLE(out,record.sourceGeneration);appendLE(out,record.startQpcTicks);
  appendLE(out,record.endQpcTicks);appendLE(out,record.qpcFrequency);
  appendLE(out,static_cast<std::uint16_t>(record.operation));
  appendLE(out,static_cast<std::uint16_t>(record.outcome));
  appendLE(out,static_cast<std::uint16_t>(record.cancellation));
  appendLE(out,std::uint16_t{0});appendLE(out,record.nativeStatus);appendLE(out,std::uint32_t{0});
 }
 if(out.size()>MaximumDiagnosticsPayloadBytes)return ProtocolError::PayloadTooLarge;
 return ProtocolError::None;
}
ProtocolError decodeDiagnosticsSnapshot(std::span<const std::byte> in,DiagnosticSnapshot& snapshot)
{
 snapshot={};
 if(in.size()>MaximumDiagnosticsPayloadBytes)return ProtocolError::PayloadTooLarge;
 if(in.size()<DiagnosticSnapshotHeaderWireSize+
              DiagnosticsOperationCount*DiagnosticAggregateWireSize)
  return ProtocolError::Truncated;
 std::size_t offset=0;std::uint16_t backend=0;
 if(!readLE(in,offset,snapshot.schemaVersion)||!readLE(in,offset,snapshot.sourceType)||
    !readLE(in,offset,backend)||!readLE(in,offset,snapshot.sourceGeneration)||
    !readLE(in,offset,snapshot.nextCursor)||!readLE(in,offset,snapshot.droppedRecordCount)||
    !readLE(in,offset,snapshot.qpcFrequency)||!readLE(in,offset,snapshot.flags)||
    !readLE(in,offset,snapshot.recordCount))return ProtocolError::Truncated;
 snapshot.backend=static_cast<DiagnosticBackend>(backend);
 if(snapshot.recordCount>DiagnosticsRingCapacity)return ProtocolError::InvalidFrameMetadata;
 const std::size_t expected=DiagnosticSnapshotHeaderWireSize+
     DiagnosticsOperationCount*DiagnosticAggregateWireSize+
     static_cast<std::size_t>(snapshot.recordCount)*DiagnosticRecordWireSize;
 if(in.size()!=expected)return ProtocolError::SizeMismatch;
 for(auto& aggregate:snapshot.aggregates)
 {
  if(!readLE(in,offset,aggregate.count)||!readLE(in,offset,aggregate.totalDurationNanoseconds)||
     !readLE(in,offset,aggregate.maximumDurationNanoseconds)||
     !readLE(in,offset,aggregate.lastDurationNanoseconds))return ProtocolError::Truncated;
  for(auto& count:aggregate.outcomeCounts)if(!readLE(in,offset,count))return ProtocolError::Truncated;
 }
 for(std::uint32_t i=0;i<snapshot.recordCount;++i)
 {
  auto& record=snapshot.records[i];std::uint16_t operation=0,outcome=0,cancellation=0,reserved16=0;
  std::uint32_t reserved32=0;
  if(!readLE(in,offset,record.cursor)||!readLE(in,offset,record.operationId)||
     !readLE(in,offset,record.requestId)||!readLE(in,offset,record.sourceGeneration)||
     !readLE(in,offset,record.startQpcTicks)||!readLE(in,offset,record.endQpcTicks)||
     !readLE(in,offset,record.qpcFrequency)||!readLE(in,offset,operation)||
     !readLE(in,offset,outcome)||!readLE(in,offset,cancellation)||
     !readLE(in,offset,reserved16)||!readLE(in,offset,record.nativeStatus)||
     !readLE(in,offset,reserved32))return ProtocolError::Truncated;
  if(reserved16||reserved32)return ProtocolError::InvalidFrameMetadata;
  record.operation=static_cast<DiagnosticOperation>(operation);
  record.outcome=static_cast<DiagnosticOutcome>(outcome);
  record.cancellation=static_cast<DiagnosticCancellation>(cancellation);
 }
 return validDiagnosticSnapshot(snapshot)?ProtocolError::None:ProtocolError::InvalidFrameMetadata;
}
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
 if(magic!=WireMagic)return ProtocolError::BadMagic;if(major!=ProtocolMajor||minor>ProtocolMinor)return ProtocolError::UnsupportedVersion;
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
 if(d.geometry)
 {
  const auto& g=*d.geometry;
  if(g.version!=1||!g.revision||g.sourceWidth!=d.width||g.sourceHeight!=d.height||
     (g.space!=SourceGeometrySpace::SourceFramePixels&&g.space!=SourceGeometrySpace::CameraSensorPixels&&
      g.space!=SourceGeometrySpace::ClientPixels&&g.space!=SourceGeometrySpace::WindowPixels&&
      g.space!=SourceGeometrySpace::RectifiedFramePixels))
   return ProtocolError::InvalidFrameMetadata;
  if(g.sourceToDesktopAvailable)
  {
   for(double v:g.sourceToDesktop)if(!std::isfinite(v))return ProtocolError::InvalidFrameMetadata;
   const double det=g.sourceToDesktop[0]*g.sourceToDesktop[4]-g.sourceToDesktop[1]*g.sourceToDesktop[3];
   if(!std::isfinite(det)||det==0.0)return ProtocolError::InvalidFrameMetadata;
   const double w=static_cast<double>(g.sourceWidth),hh=static_cast<double>(g.sourceHeight);
   const double corners[4][2]={{0,0},{w,0},{w,hh},{0,hh}};
   for(const auto& p:corners)
   {
    const double x=g.sourceToDesktop[0]*p[0]+g.sourceToDesktop[1]*p[1]+g.sourceToDesktop[2];
    const double y=g.sourceToDesktop[3]*p[0]+g.sourceToDesktop[4]*p[1]+g.sourceToDesktop[5];
    if(!std::isfinite(x)||!std::isfinite(y))return ProtocolError::InvalidFrameMetadata;
   }
  }
  else
  {
   for(double v:g.sourceToDesktop)if(v!=0.0)return ProtocolError::InvalidFrameMetadata;
  }
  if(g.rectifiedToSourceAvailable)
  {
   if(g.space!=SourceGeometrySpace::RectifiedFramePixels||!g.calibrationRevision)
    return ProtocolError::InvalidFrameMetadata;
   for(double v:g.rectifiedToSource)if(!std::isfinite(v))return ProtocolError::InvalidFrameMetadata;
   const auto& m=g.rectifiedToSource;
   const double det=m[0]*(m[4]*m[8]-m[5]*m[7])-m[1]*(m[3]*m[8]-m[5]*m[6])+m[2]*(m[3]*m[7]-m[4]*m[6]);
   if(!std::isfinite(det)||det==0.0)return ProtocolError::InvalidFrameMetadata;
   const double w=static_cast<double>(g.sourceWidth),hh=static_cast<double>(g.sourceHeight);
   const double corners[4][2]={{0,0},{w,0},{w,hh},{0,hh}};
   double sign=0.0;
   for(const auto& p:corners)
   {
    const double den=m[6]*p[0]+m[7]*p[1]+m[8];
    const double scale=std::max({1.0,std::abs(m[6]*p[0]),std::abs(m[7]*p[1]),std::abs(m[8])});
    if(!std::isfinite(den)||std::abs(den)<=1.0e-12*scale)return ProtocolError::InvalidFrameMetadata;
    const double current=den>0.0?1.0:-1.0;if(sign!=0.0&&sign!=current)return ProtocolError::InvalidFrameMetadata;sign=current;
    const double x=(m[0]*p[0]+m[1]*p[1]+m[2])/den;
    const double y=(m[3]*p[0]+m[4]*p[1]+m[5])/den;
    if(!std::isfinite(x)||!std::isfinite(y)||x<0.0||y<0.0||x>w||y>hh)return ProtocolError::InvalidFrameMetadata;
   }
  }
  else
  {
   if(g.space==SourceGeometrySpace::RectifiedFramePixels||g.calibrationRevision)
    return ProtocolError::InvalidFrameMetadata;
   for(double v:g.rectifiedToSource)if(v!=0.0)return ProtocolError::InvalidFrameMetadata;
  }
 }
 return ProtocolError::None;
}
ProtocolError encodeFrameDescriptor(const FrameDescriptor&d,std::vector<std::byte>&out){
 out.clear();out.reserve(FrameDescriptorWireSize);appendLE(out,d.width);appendLE(out,d.height);appendLE(out,d.rowStride);appendLE(out,static_cast<std::uint32_t>(d.pixelFormat));appendLE(out,d.payloadBytes);appendLE(out,d.sourceGeneration);appendLE(out,d.sequence);appendLE(out,d.displayFrameNumber);appendLE(out,d.capturedQpcTicks);appendLE(out,d.qpcFrequency);appendLE(out,d.mediaTimestampNanoseconds);out.push_back(static_cast<std::byte>(d.mediaTimestampDomain));for(int i=0;i<7;++i)out.push_back(std::byte{0});
 if(d.geometry){const auto&g=*d.geometry;const std::uint32_t flags=(g.sourceToDesktopAvailable?1U:0U)|(g.rectifiedToSourceAvailable?2U:0U);appendLE(out,g.version);appendLE(out,static_cast<std::uint32_t>(g.space));appendLE(out,g.revision);appendLE(out,g.sourceWidth);appendLE(out,g.sourceHeight);appendLE(out,flags);for(double v:g.sourceToDesktop)appendDouble(out,v);appendLE(out,g.calibrationRevision);for(double v:g.rectifiedToSource)appendDouble(out,v);}
 else {appendLE(out,std::uint32_t{0});appendLE(out,std::uint32_t{0});appendLE(out,std::uint64_t{0});appendLE(out,std::uint32_t{0});appendLE(out,std::uint32_t{0});appendLE(out,std::uint32_t{0});for(int i=0;i<6;++i)appendDouble(out,0.0);appendLE(out,std::uint64_t{0});for(int i=0;i<9;++i)appendDouble(out,0.0);}
 for(int i=0;i<4;++i)out.push_back(std::byte{0});
 return out.size()==FrameDescriptorWireSize?ProtocolError::None:ProtocolError::InvalidFrameMetadata;
}
ProtocolError decodeFrameDescriptor(std::span<const std::byte>in,FrameDescriptor&d){
 d={};if(in.size()!=FrameDescriptorWireSize)return ProtocolError::SizeMismatch;std::size_t o=0;std::uint32_t pixel=0;
 if(!readLE(in,o,d.width)||!readLE(in,o,d.height)||!readLE(in,o,d.rowStride)||!readLE(in,o,pixel)||!readLE(in,o,d.payloadBytes)||!readLE(in,o,d.sourceGeneration)||!readLE(in,o,d.sequence)||!readLE(in,o,d.displayFrameNumber)||!readLE(in,o,d.capturedQpcTicks)||!readLE(in,o,d.qpcFrequency)||!readLE(in,o,d.mediaTimestampNanoseconds))return ProtocolError::Truncated;
 d.pixelFormat=static_cast<PixelFormat>(pixel);d.mediaTimestampDomain=static_cast<MediaTimestampDomain>(std::to_integer<std::uint8_t>(in[o++]));for(int i=0;i<7;++i)if(in[o++]!=std::byte{0})return ProtocolError::InvalidFrameMetadata;
 std::uint32_t version=0,space=0,width=0,height=0,flags=0;std::uint64_t revision=0,calibrationRevision=0;std::array<double,6> matrix{};std::array<double,9> rectifiedMatrix{};
 if(!readLE(in,o,version)||!readLE(in,o,space)||!readLE(in,o,revision)||!readLE(in,o,width)||!readLE(in,o,height)||!readLE(in,o,flags))return ProtocolError::Truncated;
 for(double&v:matrix)if(!readDouble(in,o,v))return ProtocolError::Truncated;
 if(!readLE(in,o,calibrationRevision))return ProtocolError::Truncated;
 for(double&v:rectifiedMatrix)if(!readDouble(in,o,v))return ProtocolError::Truncated;
 for(int i=0;i<4;++i)if(in[o++]!=std::byte{0})return ProtocolError::InvalidFrameMetadata;
 if(version==0){if(space||revision||width||height||flags||calibrationRevision)return ProtocolError::InvalidFrameMetadata;for(double v:matrix)if(v!=0.0)return ProtocolError::InvalidFrameMetadata;for(double v:rectifiedMatrix)if(v!=0.0)return ProtocolError::InvalidFrameMetadata;}
 else {if(flags>3)return ProtocolError::InvalidFrameMetadata;SourceGeometryDescriptor g;g.version=version;g.space=static_cast<SourceGeometrySpace>(space);g.revision=revision;g.sourceWidth=width;g.sourceHeight=height;g.sourceToDesktopAvailable=(flags&1U)!=0;g.sourceToDesktop=matrix;g.rectifiedToSourceAvailable=(flags&2U)!=0;g.calibrationRevision=calibrationRevision;g.rectifiedToSource=rectifiedMatrix;d.geometry=g;}
 return ProtocolError::None;
}
bool validWebcamCalibration(const WebcamPerspectiveCalibration& calibration) noexcept
{
 if(calibration.version!=1||calibration.sourceWidth<16||calibration.sourceHeight<16||
    calibration.sourceWidth>8192||calibration.sourceHeight>8192||!calibration.revision||
    static_cast<std::uint64_t>(calibration.sourceWidth)*calibration.sourceHeight>40000000ULL)
  return false;
 std::array<std::array<double,2>,4> points{};
 for(std::size_t i=0;i<4;++i)
 {
  const double x=calibration.corners[i*2],y=calibration.corners[i*2+1];
  if(!std::isfinite(x)||!std::isfinite(y)||x<0.0||y<0.0||
     x>calibration.sourceWidth||y>calibration.sourceHeight)return false;
  points[i]={x,y};
 }
 double twiceArea=0.0,sign=0.0;
 for(std::size_t i=0;i<4;++i)
 {
  const auto&a=points[i];const auto&b=points[(i+1)%4];const auto&d=points[(i+2)%4];
  const double ex=b[0]-a[0],ey=b[1]-a[1],nx=d[0]-b[0],ny=d[1]-b[1];
  const double cross=ex*ny-ey*nx;
  if(!std::isfinite(cross)||std::abs(cross)<1.0e-6||std::hypot(ex,ey)<8.0)return false;
  const double current=cross>0.0?1.0:-1.0;
  if(sign!=0.0&&sign!=current)return false;
  sign=current;twiceArea+=a[0]*b[1]-b[0]*a[1];
 }
 return std::isfinite(twiceArea)&&twiceArea>=128.0;
}
ProtocolError encodeSourceConfiguration(const SourceConfiguration&c,std::vector<std::byte>&out){
 out.clear();
 const auto validText=[](const std::string&v,std::size_t max,bool allowEmpty){return (allowEmpty&&v.empty())||(!v.empty()&&v.size()<=max&&validUtf8Path(v));};
 bool valid=false;
 switch(c.type){
 case WorkerSourceType::RecordedFile:
  valid=validText(c.filePathUtf8,MaximumSourcePathBytes,false)&&c.webcamSymbolicLinkUtf8.empty()&&c.cameraIndex==-1&&c.cameraBackend==0&&c.windowHandle==0&&c.targetProcessId==0&&c.processCreationTime==0&&c.windowClassUtf8.empty()&&!c.webcamCalibration&&(c.rangeEndNanoseconds==0||c.rangeEndNanoseconds>c.rangeStartNanoseconds);break;
 case WorkerSourceType::WebcamDevice:
  valid=c.filePathUtf8.empty()&&c.rangeStartNanoseconds==0&&c.rangeEndNanoseconds==0&&validText(c.webcamSymbolicLinkUtf8,MaximumDeviceIdBytes,true)&&(!c.webcamSymbolicLinkUtf8.empty()||c.cameraIndex>=0)&&c.windowHandle==0&&c.targetProcessId==0&&c.processCreationTime==0&&c.windowClassUtf8.empty()&&(!c.webcamCalibration||validWebcamCalibration(*c.webcamCalibration));break;
 case WorkerSourceType::DirectWindow:
  valid=c.filePathUtf8.empty()&&c.rangeStartNanoseconds==0&&c.rangeEndNanoseconds==0&&c.webcamSymbolicLinkUtf8.empty()&&c.cameraIndex==-1&&c.cameraBackend==0&&c.windowHandle!=0&&c.targetProcessId!=0&&c.processCreationTime!=0&&!c.webcamCalibration&&validText(c.windowClassUtf8,MaximumWindowClassBytes,false);break;
 default:break;
 }
 if(!valid)return ProtocolError::InvalidSourceConfiguration;
 const std::uint32_t calibrationBytes=c.webcamCalibration?84U:0U;
 out.reserve(SourceConfigurationHeaderWireSize+c.filePathUtf8.size()+c.webcamSymbolicLinkUtf8.size()+c.windowClassUtf8.size()+calibrationBytes);
 appendLE(out,std::uint16_t{4});appendLE(out,static_cast<std::uint16_t>(c.type));appendLE(out,c.rangeStartNanoseconds);appendLE(out,c.rangeEndNanoseconds);
 appendLE(out,c.cameraIndex);appendLE(out,c.cameraBackend);appendLE(out,c.windowHandle);appendLE(out,c.targetProcessId);appendLE(out,c.processCreationTime);
 appendLE(out,static_cast<std::uint32_t>(c.filePathUtf8.size()));appendLE(out,static_cast<std::uint32_t>(c.webcamSymbolicLinkUtf8.size()));appendLE(out,static_cast<std::uint32_t>(c.windowClassUtf8.size()));appendLE(out,calibrationBytes);
 for(unsigned char ch:c.filePathUtf8)out.push_back(static_cast<std::byte>(ch));
 for(unsigned char ch:c.webcamSymbolicLinkUtf8)out.push_back(static_cast<std::byte>(ch));
 for(unsigned char ch:c.windowClassUtf8)out.push_back(static_cast<std::byte>(ch));
 if(c.webcamCalibration){const auto&cal=*c.webcamCalibration;appendLE(out,cal.version);appendLE(out,cal.sourceWidth);appendLE(out,cal.sourceHeight);appendLE(out,cal.revision);for(double value:cal.corners)appendDouble(out,value);}
 return ProtocolError::None;
}
ProtocolError decodeSourceConfiguration(std::span<const std::byte>in,SourceConfiguration&c){
 c={};if(in.size()<SourceConfigurationHeaderWireSize||in.size()>SourceConfigurationHeaderWireSize+MaximumSourcePathBytes+MaximumDeviceIdBytes+MaximumWindowClassBytes+84U)return ProtocolError::InvalidSourceConfiguration;
 std::size_t o=0;std::uint16_t version=0,type=0;std::uint32_t fileBytes=0,deviceBytes=0,classBytes=0,calibrationBytes=0;
 if(!readLE(in,o,version)||!readLE(in,o,type)||!readLE(in,o,c.rangeStartNanoseconds)||!readLE(in,o,c.rangeEndNanoseconds)||!readLE(in,o,c.cameraIndex)||!readLE(in,o,c.cameraBackend)||!readLE(in,o,c.windowHandle)||!readLE(in,o,c.targetProcessId)||!readLE(in,o,c.processCreationTime)||!readLE(in,o,fileBytes)||!readLE(in,o,deviceBytes)||!readLE(in,o,classBytes)||!readLE(in,o,calibrationBytes)||version!=4)return ProtocolError::InvalidSourceConfiguration;
 const std::uint64_t total=static_cast<std::uint64_t>(fileBytes)+deviceBytes+classBytes+calibrationBytes;
 if(total!=in.size()-o||fileBytes>MaximumSourcePathBytes||deviceBytes>MaximumDeviceIdBytes||classBytes>MaximumWindowClassBytes||(calibrationBytes!=0&&calibrationBytes!=84))return ProtocolError::InvalidSourceConfiguration;
 c.type=static_cast<WorkerSourceType>(type);
 c.filePathUtf8.assign(reinterpret_cast<const char*>(in.data()+o),fileBytes);o+=fileBytes;
 c.webcamSymbolicLinkUtf8.assign(reinterpret_cast<const char*>(in.data()+o),deviceBytes);o+=deviceBytes;
 c.windowClassUtf8.assign(reinterpret_cast<const char*>(in.data()+o),classBytes);o+=classBytes;
 if(calibrationBytes)
 {
  WebcamPerspectiveCalibration calibration;
  if(!readLE(in,o,calibration.version)||!readLE(in,o,calibration.sourceWidth)||!readLE(in,o,calibration.sourceHeight)||!readLE(in,o,calibration.revision))return ProtocolError::InvalidSourceConfiguration;
  for(double&value:calibration.corners)if(!readDouble(in,o,value))return ProtocolError::InvalidSourceConfiguration;
  c.webcamCalibration=calibration;
 }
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
} // namespace captureipc
