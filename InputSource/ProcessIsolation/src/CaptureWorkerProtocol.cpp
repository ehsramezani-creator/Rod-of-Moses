#include "CaptureWorkerProtocol.h"
#include <bit>
#include <limits>
#include <type_traits>

namespace captureipc
{
namespace
{
template <typename T>
void appendLittleEndian(std::vector<std::byte>& out, T value)
{
    static_assert(std::is_integral_v<T>);
    using U=std::make_unsigned_t<T>;
    const U bits = [&]() {
        if constexpr (std::is_signed_v<T>) return std::bit_cast<U>(value);
        else return static_cast<U>(value);
    }();
    for (std::size_t i=0;i<sizeof(T);++i)
        out.push_back(static_cast<std::byte>((bits >> static_cast<unsigned>(i*8U)) & U{0xFF}));
}
template <typename T>
bool readLittleEndian(std::span<const std::byte> in,std::size_t& offset,T& value)
{
    static_assert(std::is_integral_v<T>);
    if(offset>in.size() || in.size()-offset<sizeof(T)) return false;
    using U=std::make_unsigned_t<T>;
    U bits=0;
    for(std::size_t i=0;i<sizeof(T);++i) {
        const U octet=std::to_integer<U>(in[offset+i]);
        bits |= static_cast<U>(octet << static_cast<unsigned>(i*8U));
    }
    offset+=sizeof(T);
    if constexpr(std::is_signed_v<T>) value=std::bit_cast<T>(bits);
    else value=bits;
    return true;
}
bool knownPixel(PixelFormat f) noexcept {
    return f==PixelFormat::Bgr24 || f==PixelFormat::Bgra32 || f==PixelFormat::Gray8;
}
std::uint64_t bpp(PixelFormat f) noexcept {
    switch(f) { case PixelFormat::Bgr24:return 3; case PixelFormat::Bgra32:return 4;
    case PixelFormat::Gray8:return 1; }
    return 0;
}
}
bool isKnownMessageType(MessageType t) noexcept {
    const auto v=static_cast<std::uint16_t>(t);
    return v>=1 && v<=15;
}
bool isZeroNonce(const SessionNonce& n) noexcept {
    for(auto b:n) if(b!=0) return false;
    return true;
}
ProtocolError encodeMessage(const WireMessage& m,std::size_t max,std::vector<std::byte>& out)
{
    out.clear();
    if(!isKnownMessageType(m.type)) return ProtocolError::InvalidMessageType;
    if(m.flags!=0) return ProtocolError::InvalidFlags;
    if(m.requestId==0 || isZeroNonce(m.sessionNonce)) return ProtocolError::InvalidRequestId;
    if(m.payload.size()>max || m.payload.size()>std::numeric_limits<std::size_t>::max()-WireHeaderSize)
        return ProtocolError::PayloadTooLarge;
    out.reserve(WireHeaderSize+m.payload.size());
    appendLittleEndian(out,WireMagic); appendLittleEndian(out,ProtocolMajor);
    appendLittleEndian(out,ProtocolMinor); appendLittleEndian(out,static_cast<std::uint16_t>(m.type));
    appendLittleEndian(out,m.flags); appendLittleEndian(out,m.requestId);
    for(auto b:m.sessionNonce) out.push_back(static_cast<std::byte>(b));
    appendLittleEndian(out,static_cast<std::uint64_t>(m.payload.size()));
    out.insert(out.end(),m.payload.begin(),m.payload.end());
    return ProtocolError::None;
}
ProtocolError decodeMessage(std::span<const std::byte> in,std::size_t max,WireMessage& m)
{
    m={};
    if(in.size()<WireHeaderSize) return ProtocolError::Truncated;
    std::size_t off=0; std::uint32_t magic=0; std::uint16_t major=0,minor=0,type=0,flags=0;
    std::uint64_t request=0,payload=0;
    if(!readLittleEndian(in,off,magic)||!readLittleEndian(in,off,major)||
       !readLittleEndian(in,off,minor)||!readLittleEndian(in,off,type)||
       !readLittleEndian(in,off,flags)||!readLittleEndian(in,off,request))
        return ProtocolError::Truncated;
    SessionNonce nonce{};
    for(auto& b:nonce) b=std::to_integer<std::uint8_t>(in[off++]);
    if(!readLittleEndian(in,off,payload)) return ProtocolError::Truncated;
    if(magic!=WireMagic) return ProtocolError::BadMagic;
    if(major!=ProtocolMajor || minor>ProtocolMinor) return ProtocolError::UnsupportedVersion;
    const auto messageType=static_cast<MessageType>(type);
    if(!isKnownMessageType(messageType)) return ProtocolError::InvalidMessageType;
    if(flags!=0) return ProtocolError::InvalidFlags;
    if(request==0 || isZeroNonce(nonce)) return ProtocolError::InvalidRequestId;
    if(payload>max || payload>static_cast<std::uint64_t>(std::numeric_limits<std::size_t>::max()))
        return ProtocolError::PayloadTooLarge;
    if(in.size()-WireHeaderSize!=static_cast<std::size_t>(payload)) return ProtocolError::SizeMismatch;
    m.type=messageType; m.flags=flags; m.requestId=request; m.sessionNonce=nonce;
    m.payload.assign(in.begin()+static_cast<std::ptrdiff_t>(WireHeaderSize),in.end());
    return ProtocolError::None;
}
ProtocolError validateFrameDescriptor(const FrameDescriptor& d,std::uint32_t maxW,
                                      std::uint32_t maxH,std::uint64_t maxBytes)
{
    if(d.width==0||d.height==0||maxW==0||maxH==0||d.width>maxW||d.height>maxH||
       !knownPixel(d.pixelFormat)||d.qpcFrequency<=0||d.capturedQpcTicks<0||maxBytes==0)
        return ProtocolError::InvalidFrameMetadata;
    const std::uint64_t minimumRow=static_cast<std::uint64_t>(d.width)*bpp(d.pixelFormat);
    if(d.rowStride<minimumRow) return ProtocolError::InvalidFrameMetadata;
    if(d.rowStride>std::numeric_limits<std::uint64_t>::max()/d.height)
        return ProtocolError::InvalidFrameMetadata;
    const auto expected=static_cast<std::uint64_t>(d.rowStride)*d.height;
    if(d.payloadBytes!=expected||d.payloadBytes>maxBytes) return ProtocolError::InvalidFrameMetadata;
    if(d.mediaTimestampDomain!=MediaTimestampDomain::Unknown &&
       d.mediaTimestampDomain!=MediaTimestampDomain::MediaTimeline)
        return ProtocolError::InvalidFrameMetadata;
    if(d.mediaTimestampDomain==MediaTimestampDomain::Unknown && d.mediaTimestampNanoseconds!=0)
        return ProtocolError::InvalidFrameMetadata;
    return ProtocolError::None;
}
ProtocolError encodeFrameDescriptor(const FrameDescriptor& d,std::vector<std::byte>& out)
{
    out.clear(); out.reserve(FrameDescriptorWireSize);
    appendLittleEndian(out,d.width); appendLittleEndian(out,d.height); appendLittleEndian(out,d.rowStride);
    appendLittleEndian(out,static_cast<std::uint32_t>(d.pixelFormat)); appendLittleEndian(out,d.payloadBytes);
    appendLittleEndian(out,d.sourceGeneration); appendLittleEndian(out,d.sequence);
    appendLittleEndian(out,d.displayFrameNumber); appendLittleEndian(out,d.capturedQpcTicks);
    appendLittleEndian(out,d.qpcFrequency); appendLittleEndian(out,d.mediaTimestampNanoseconds);
    out.push_back(static_cast<std::byte>(d.mediaTimestampDomain));
    for(int i=0;i<7;++i) out.push_back(std::byte{0});
    return out.size()==FrameDescriptorWireSize?ProtocolError::None:ProtocolError::InvalidFrameMetadata;
}
ProtocolError decodeFrameDescriptor(std::span<const std::byte> in,FrameDescriptor& d)
{
    d={}; if(in.size()!=FrameDescriptorWireSize) return ProtocolError::SizeMismatch;
    std::size_t off=0; std::uint32_t pixel=0;
    if(!readLittleEndian(in,off,d.width)||!readLittleEndian(in,off,d.height)||
       !readLittleEndian(in,off,d.rowStride)||!readLittleEndian(in,off,pixel)||
       !readLittleEndian(in,off,d.payloadBytes)||!readLittleEndian(in,off,d.sourceGeneration)||
       !readLittleEndian(in,off,d.sequence)||!readLittleEndian(in,off,d.displayFrameNumber)||
       !readLittleEndian(in,off,d.capturedQpcTicks)||!readLittleEndian(in,off,d.qpcFrequency)||
       !readLittleEndian(in,off,d.mediaTimestampNanoseconds)) return ProtocolError::Truncated;
    d.pixelFormat=static_cast<PixelFormat>(pixel);
    d.mediaTimestampDomain=static_cast<MediaTimestampDomain>(std::to_integer<std::uint8_t>(in[off++]));
    for(int i=0;i<7;++i) if(in[off++]!=std::byte{0}) return ProtocolError::InvalidFrameMetadata;
    return ProtocolError::None;
}
} // namespace captureipc
