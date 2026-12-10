#include "RodOfMoses/Contracts/S01ToS02/AcquiredFrameV1.h"
#include "Adaptor/AdaptorProcessor.h"
#include "FrameSource.h"
#include "StandardFrame.h"
#include <opencv2/core.hpp>
#include <cstdlib>
#include <iostream>

namespace {
using namespace rod::contracts::s01s02;
void require(bool ok, const char* message) {
    if (!ok) { std::cerr << "FAIL: " << message << '\n'; std::exit(EXIT_FAILURE); }
}
SourceKindV1 sourceKind(framecore::SourceKind v) {
    switch (v) {
    case framecore::SourceKind::Camera: return SourceKindV1::Camera;
    case framecore::SourceKind::ScreenCapture: return SourceKindV1::ScreenCapture;
    case framecore::SourceKind::RecordedFile: return SourceKindV1::RecordedFile;
    case framecore::SourceKind::NetworkStream: return SourceKindV1::NetworkStream;
    case framecore::SourceKind::Unknown: return SourceKindV1::Unknown;
    }
    return SourceKindV1::Unknown;
}
ConnectionKindV1 connectionKind(framecore::ConnectionKind v) {
    switch (v) {
    case framecore::ConnectionKind::USB: return ConnectionKindV1::USB;
    case framecore::ConnectionKind::WiFi: return ConnectionKindV1::WiFi;
    case framecore::ConnectionKind::Network: return ConnectionKindV1::Network;
    case framecore::ConnectionKind::VirtualDevice: return ConnectionKindV1::VirtualDevice;
    case framecore::ConnectionKind::LocalDevice: return ConnectionKindV1::LocalDevice;
    case framecore::ConnectionKind::File: return ConnectionKindV1::File;
    case framecore::ConnectionKind::Unknown: return ConnectionKindV1::Unknown;
    }
    return ConnectionKindV1::Unknown;
}
// Test-only S01 producer mapping from the current FrameCore types.
SessionStartedV1 publishSession(const framecore::StandardFrame& f,
    const framecore::SourceDescriptor& d, const std::string& id, std::uint64_t generation) {
    SessionStartedV1 e;
    e.sessionId=id; e.generation=generation;
    e.source.sourceName=f.sourceName;
    e.source.displayName=d.displayName.empty()?f.sourceName:d.displayName;
    e.source.sourceId=d.sourceId; e.source.sourceKind=sourceKind(d.sourceKind);
    e.source.connectionKind=connectionKind(d.connectionKind);
    e.source.backendId=d.backendId; e.source.available=d.available;
    e.source.identityStable=d.identityStable; e.source.nominalFps=d.nominalFps;
    return e;
}
FrameAcquiredV1 publishFrame(const framecore::StandardFrame& f,
    const std::string& id, std::uint64_t generation) {
    FrameAcquiredV1 e;
    e.sessionId=id; e.generation=generation; e.sequence=f.sequence;
    e.displayFrameNumber=f.displayFrameNumber; e.image=f.image.clone(); e.capturedAt=f.capturedAt;
    if (f.mediaTimestamp && f.mediaTimestamp->isValid()) {
        auto domain = f.mediaTimestamp->clockDomain ==
            framecore::MediaTimestampClockDomain::MediaTimeline
            ? MediaClockDomainV1::SourcePresentationTime : MediaClockDomainV1::Unknown;
        e.mediaTimestamp=MediaTimestampV1{f.mediaTimestamp->value.count(),domain};
    }
    return e;
}
// Test-only S02 consumer mapping into its current public input API.
framecore::SourceDescriptor consumeSession(const SessionStartedV1& e) {
    framecore::SourceDescriptor d;
    d.displayName=e.source.displayName; d.sourceId=e.source.sourceId;
    d.backendId=e.source.backendId; d.nominalFps=e.source.nominalFps;
    d.available=e.source.available; d.identityStable=e.source.identityStable;
    d.sourceGeneration=e.generation; d.sourceSessionId=e.sessionId;
    switch(e.source.sourceKind) {
    case SourceKindV1::Camera:d.sourceKind=framecore::SourceKind::Camera;break;
    case SourceKindV1::ScreenCapture:d.sourceKind=framecore::SourceKind::ScreenCapture;break;
    case SourceKindV1::RecordedFile:d.sourceKind=framecore::SourceKind::RecordedFile;break;
    case SourceKindV1::NetworkStream:d.sourceKind=framecore::SourceKind::NetworkStream;break;
    case SourceKindV1::Unknown:d.sourceKind=framecore::SourceKind::Unknown;break;
    }
    switch(e.source.connectionKind) {
    case ConnectionKindV1::USB:d.connectionKind=framecore::ConnectionKind::USB;break;
    case ConnectionKindV1::WiFi:d.connectionKind=framecore::ConnectionKind::WiFi;break;
    case ConnectionKindV1::Network:d.connectionKind=framecore::ConnectionKind::Network;break;
    case ConnectionKindV1::VirtualDevice:d.connectionKind=framecore::ConnectionKind::VirtualDevice;break;
    case ConnectionKindV1::LocalDevice:d.connectionKind=framecore::ConnectionKind::LocalDevice;break;
    case ConnectionKindV1::File:d.connectionKind=framecore::ConnectionKind::File;break;
    case ConnectionKindV1::Unknown:d.connectionKind=framecore::ConnectionKind::Unknown;break;
    }
    return d;
}
framecore::StandardFrame consumeFrame(const FrameAcquiredV1& e,const SessionStartedV1& s) {
    framecore::StandardFrame f;
    f.image=e.image.clone(); f.sourceName=s.source.sourceName; f.sequence=e.sequence;
    f.displayFrameNumber=e.displayFrameNumber; f.capturedAt=e.capturedAt;
    f.standardizedAt=e.capturedAt;
    if(e.mediaTimestamp && e.mediaTimestamp->clockDomain!=MediaClockDomainV1::Unknown)
        f.mediaTimestamp=framecore::MediaTimestamp{std::chrono::nanoseconds(e.mediaTimestamp->nanoseconds),
            framecore::MediaTimestampClockDomain::MediaTimeline};
    return f;
}
void testProducerContractAndRealAdaptorConsumer() {
    constexpr const char* id="s01-session-recorded-17";
    constexpr std::uint64_t generation=12;
    framecore::StandardFrame source;
    source.image=cv::Mat(4,6,CV_8UC3,cv::Scalar(10,20,30)).clone();
    source.sourceName="Recorded"; source.sequence=9; source.displayFrameNumber=120;
    source.capturedAt=std::chrono::steady_clock::time_point{}+std::chrono::seconds(10);
    source.standardizedAt=source.capturedAt;
    source.mediaTimestamp=framecore::MediaTimestamp{std::chrono::milliseconds(4000),
        framecore::MediaTimestampClockDomain::MediaTimeline};
    framecore::SourceDescriptor descriptor;
    descriptor.sourceId="recording://sample-17"; descriptor.displayName="sample-17.mp4";
    descriptor.sourceKind=framecore::SourceKind::RecordedFile;
    descriptor.connectionKind=framecore::ConnectionKind::File;
    descriptor.backendId="OpenCV.VideoCapture"; descriptor.nominalFps=29.97;
    descriptor.available=true; descriptor.identityStable=true;

    const auto started=publishSession(source,descriptor,id,generation);
    const auto acquired=publishFrame(source,id,generation);
    AcquiredFrameStreamValidatorV1 validator;
    require(validator.accept(started).accepted(),"contract accepts S01 session metadata");
    require(validator.accept(acquired).accepted(),"contract accepts S01 acquired frame");

    const auto s02Descriptor=consumeSession(started);
    const auto s02Frame=consumeFrame(acquired,started);
    adaptor::AdaptorProcessor s02;
    require(s02.configure(adaptor::ProcessingProfile{},adaptor::AlgorithmInputSpec{}).succeeded(),
        "real S02 processor accepts its configuration");
    require(s02.submitFrame(s02Frame,s02Descriptor,QStringLiteral("Recorded"),true).succeeded(),
        "real S02 processor accepts frame reconstructed from the contract");

    const auto info=s02.inputInfo();
    require(info.sourceId==QStringLiteral("recording://sample-17"),"source ID reaches S02");
    require(info.sourceKind==QStringLiteral("RecordedFile"),"source kind reaches S02");
    require(info.connectionKind==QStringLiteral("File"),"connection kind reaches S02");
    require(info.backendId==QStringLiteral("OpenCV.VideoCapture"),"backend ID reaches S02");
    require(info.nominalFps>29.9 && info.nominalFps<30.0,"nominal FPS reaches S02");
    require(info.frameNumber==120,"display frame number reaches S02 independently of sequence");

    adaptor::NormalizedFrame output;
    require(s02.tryGetNext(output,source.capturedAt),"S02 publishes normalized output");
    require(output.isValid(),"S02 output satisfies normalized-frame contract");
    require(output.sequence==9 && output.image.size()==cv::Size(6,4),"sequence and dimensions preserved");
    require(output.sourceDescriptor.sourceId==descriptor.sourceId &&
        output.sourceDescriptor.sourceGeneration==generation &&
        output.sourceDescriptor.sourceSessionId==id,"session provenance survives S02");
    require(output.mediaTimestamp && output.mediaTimestamp->value==std::chrono::milliseconds(4000),
        "media timestamp survives S02");
    SessionEndedV1 ended; ended.sessionId=id; ended.generation=generation;
    ended.reason=SessionEndReasonV1::UserStopped;
    require(validator.accept(ended).accepted(),"contract accepts matching session end");
}
}
int main() {
    testProducerContractAndRealAdaptorConsumer();
    std::cout << "S01-to-S02 runtime bridge integration test passed.\n";
    return EXIT_SUCCESS;
}
