#include "Adaptor/S02ToS03FramePublisher.h"
#include <utility>
namespace adaptor {
std::shared_ptr<const rod::contracts::s02s03::FrameV1> S02ToS03FramePublisher::publish(const NormalizedFrame& s,std::string id){
 using namespace rod::contracts::s02s03;if(!s.isValid()||id.empty())return{};auto d=std::make_shared<FrameV1>();d->image=s.image.clone();
 switch(s.pixelFormat){case PixelFormat::BGR8:d->pixelFormat=PixelFormatV1::BGR8;break;case PixelFormat::RGB8:d->pixelFormat=PixelFormatV1::RGB8;break;case PixelFormat::GRAY8:d->pixelFormat=PixelFormatV1::GRAY8;break;case PixelFormat::BGRA8:d->pixelFormat=PixelFormatV1::BGRA8;break;case PixelFormat::HSV8:d->pixelFormat=PixelFormatV1::HSV8;break;}
 switch(s.colorSpace){case ColorSpace::BGR:d->colorSpace=ColorSpaceV1::BGR;break;case ColorSpace::RGB:d->colorSpace=ColorSpaceV1::RGB;break;case ColorSpace::Gray:d->colorSpace=ColorSpaceV1::Gray;break;case ColorSpace::HSV:d->colorSpace=ColorSpaceV1::HSV;break;}
 d->capturedAt=s.capturedAt;d->normalizedAt=s.normalizedAt;d->sessionId=std::move(id);d->sequence=s.sequence;
 if(s.mediaTimestamp)d->mediaTimestamp=MediaTimestampV1{s.mediaTimestamp->nanoseconds,static_cast<MediaClockDomainV1>(s.mediaTimestamp->clockDomain)};
 if(s.coordinateTransform){const auto&f=*s.coordinateTransform;CoordinateTransformV1 t;t.version=f.version;t.fromSpace=static_cast<CoordinateSpaceV1>(f.fromSpace);t.toSpace=static_cast<CoordinateSpaceV1>(f.toSpace);t.inputWidth=f.inputWidth;t.inputHeight=f.inputHeight;t.outputWidth=f.outputWidth;t.outputHeight=f.outputHeight;t.matrix=f.matrix;t.validInputRegion={f.validInputRegion.x,f.validInputRegion.y,f.validInputRegion.width,f.validInputRegion.height};t.operation=static_cast<CoordinateTransformOperationV1>(f.operation);if(t.isValid())d->coordinateTransform=t;}
 return d->isValid()?std::shared_ptr<const FrameV1>(std::move(d)):nullptr;
}}
