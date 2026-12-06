#include "Adaptor/ProjectiveCoordinateTransform.h"

#include <cmath>
#include <cstdlib>
#include <iostream>
#include <limits>

namespace
{
int assertions = 0;

void expect(bool condition, const char* message)
{
    ++assertions;
    if (!condition)
    {
        std::cerr << "FAILED: " << message << '\n';
        std::exit(EXIT_FAILURE);
    }
}

adaptor::CoordinateTransformV2 makePerspectiveTransform()
{
    using namespace adaptor;
    CoordinateTransformV2 transform;
    transform.fromSpace = CoordinateSpace::StandardFramePixels;
    transform.toSpace = CoordinateSpace::DesktopPixels;
    transform.inputBounds = {0.0, 0.0, 1.0, 1.0};
    transform.outputBounds = {0.0, 0.0, 1.0, 1.0};

    // The valid source region is a trapezoid produced by an oblique view of
    // a planar rectangle. This homography maps its four corners to a square.
    transform.validInputRegion.points = {{
        {0.0, 0.0}, {1.0, 0.0}, {2.0 / 3.0, 2.0 / 3.0}, {0.0, 2.0 / 3.0}
    }};
    transform.matrix = {
        1.0, 0.0, 0.0,
        0.0, 1.0, 0.0,
        0.0, -0.5, 1.0
    };
    transform.sourceId = "camera://test";
    transform.sourceSessionId = "session:1";
    transform.sourceGeneration = 3;
    transform.frameSequence = 12;
    transform.sourceGeometryRevision = 7;
    transform.calibrationId = "screen-plane-calibration-1";
    transform.calibrationRevision = 1;
    transform.provenance = CoordinateTransformProvenance::UserCalibrated;
    return transform;
}

void perspectiveCornersAndInteriorMap()
{
    using namespace adaptor;
    const auto transform = makePerspectiveTransform();
    expect(transform.isValid(), "calibrated trapezoid homography is valid");

    const CoordinatePoint source[] = {
        {0.0, 0.0}, {1.0, 0.0},
        {2.0 / 3.0, 2.0 / 3.0}, {0.0, 2.0 / 3.0}
    };
    const CoordinatePoint expected[] = {
        {0.0, 0.0}, {1.0, 0.0}, {1.0, 1.0}, {0.0, 1.0}
    };
    for (int i = 0; i < 4; ++i)
    {
        const auto mapped = transform.mapPoint(source[i]);
        expect(mapped.hasValue && mapped.status == CoordinateMappingStatus::Valid,
               "each calibrated corner maps inside the target plane");
        expect(std::abs(mapped.point.x - expected[i].x) < 1.0e-9 &&
               std::abs(mapped.point.y - expected[i].y) < 1.0e-9,
               "homography maps trapezoid corners to rectangle corners");
    }

    const auto interior = transform.mapPoint({1.0 / 3.0, 1.0 / 3.0});
    expect(interior.status == CoordinateMappingStatus::Valid &&
           std::abs(interior.point.x - 0.4) < 1.0e-9 &&
           std::abs(interior.point.y - 0.4) < 1.0e-9,
           "interior points use the projective denominator");
}

void quadrilateralMappingDoesNotCollapseToBoundingBox()
{
    using namespace adaptor;
    const auto transform = makePerspectiveTransform();
    const auto mapped = transform.mapRectangle({0.1, 0.1, 0.3, 0.3});
    expect(mapped.hasValue && mapped.status == CoordinateMappingStatus::Valid,
           "rectangle within calibrated polygon maps successfully");

    const auto& q = mapped.quadrilateral.points;
    expect(std::abs(q[0].x - 0.10526315789473684) < 1.0e-9 &&
           std::abs(q[0].y - 0.10526315789473684) < 1.0e-9,
           "top-left corner is perspective mapped");
    expect(std::abs(q[2].x - 0.5) < 1.0e-9 &&
           std::abs(q[2].y - 0.5) < 1.0e-9,
           "bottom-right corner remains a distinct quadrilateral vertex");
}

void inverseRoundTripAndNegativeDesktopOrigin()
{
    using namespace adaptor;
    auto transform = makePerspectiveTransform();
    transform.outputBounds = {-1920.0, 0.0, 1920.0, 1080.0};
    transform.matrix = {
        1920.0, 960.0, -1920.0,
        0.0, 1080.0, 0.0,
        0.0, -0.5, 1.0
    };
    expect(transform.isValid(), "desktop transform accepts a negative virtual origin");

    const auto negativeOriginCorner = transform.mapPoint({0.0, 2.0 / 3.0});
    expect(negativeOriginCorner.hasValue &&
           negativeOriginCorner.status == CoordinateMappingStatus::Valid &&
           std::abs(negativeOriginCorner.point.x + 1920.0) < 1.0e-9 &&
           std::abs(negativeOriginCorner.point.y - 1080.0) < 1.0e-9,
           "projective boundary rounding preserves the negative desktop edge");

    const auto inverse = transform.inverse();
    expect(inverse.has_value() && inverse->isValid(),
           "projective transform exposes a valid inverse");
    const auto forwardAgain = inverse->inverse();
    expect(forwardAgain.has_value() && forwardAgain->isValid(),
           "inverse homography remains invertible with translated pixel coordinates");

    const CoordinatePoint original{1.0 / 3.0, 1.0 / 3.0};
    const auto mapped = transform.mapPoint(original);
    const auto restored = inverse->mapPoint(mapped.point);
    expect(mapped.hasValue && restored.hasValue &&
           restored.status == CoordinateMappingStatus::Valid &&
           std::abs(restored.point.x - original.x) < 1.0e-9 &&
           std::abs(restored.point.y - original.y) < 1.0e-9,
           "forward and inverse projective mappings round-trip");
}

void invalidCalibrationIsRejected()
{
    using namespace adaptor;
    auto transform = makePerspectiveTransform();
    transform.calibrationId.clear();
    expect(!transform.isValid(),
           "user-calibrated transform requires a calibration identifier");

    transform = makePerspectiveTransform();
    transform.matrix[7] = -2.0;
    expect(!transform.isValid(),
           "homography whose denominator crosses zero in the valid polygon is rejected");

    transform = makePerspectiveTransform();
    transform.validInputRegion.points = {{
        {0.0, 0.0}, {1.0, 0.0}, {0.2, 0.2}, {0.0, 2.0 / 3.0}
    }};
    expect(!transform.isValid(),
           "non-convex or degenerate calibration polygon is rejected");

    transform = makePerspectiveTransform();
    const auto invalid = transform.mapPoint({
        std::numeric_limits<double>::quiet_NaN(), 0.2});
    expect(invalid.status == CoordinateMappingStatus::InvalidInput &&
           !invalid.hasValue,
           "non-finite source points are rejected");
}
} // namespace

int main()
{
    perspectiveCornersAndInteriorMap();
    quadrilateralMappingDoesNotCollapseToBoundingBox();
    inverseRoundTripAndNegativeDesktopOrigin();
    invalidCalibrationIsRejected();

    std::cout << "All projective coordinate transform tests passed ("
              << assertions << " assertions).\n";
    return EXIT_SUCCESS;
}
