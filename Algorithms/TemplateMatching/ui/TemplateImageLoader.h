#pragma once

#include <QByteArray>
#include <QBuffer>
#include <QFile>
#include <QIODevice>
#include <QFileDialog>
#include <QImageReader>
#include <QString>
#include <QSize>
#include <QWidget>

#include <opencv2/imgcodecs.hpp>

#include <limits>

class TemplateImageLoader final
{
public:
    // Keep both encoded input and decoded allocation bounded. The header is
    // inspected with Qt before OpenCV allocates the decoded pixel buffer.
    static constexpr qint64 MaximumEncodedBytes = 32LL * 1024LL * 1024LL;
    static constexpr int MaximumDimension = 8192;
    static constexpr qint64 MaximumPixelCount = 40LL * 1000LL * 1000LL;

    static bool load(QWidget* parent, cv::Mat& image,
                     QString& selectedPath, QString& error)
    {
        image.release();
        selectedPath = QFileDialog::getOpenFileName(
            parent, "Select Template Image", QString(),
            "Images (*.png *.jpg *.jpeg *.bmp *.tif *.tiff)");
        if (selectedPath.isEmpty())
            return false;

        QFile file(selectedPath);
        if (!file.open(QIODevice::ReadOnly))
        {
            error = file.errorString();
            return false;
        }

        if (file.size() <= 0 || file.size() > MaximumEncodedBytes)
        {
            error = "The selected image file is empty or exceeds the 32 MiB limit.";
            return false;
        }

        // Read at most one byte beyond the limit. Do not use readAll() on an
        // untrusted file whose reported size may be stale or unusual.
        const QByteArray bytes = file.read(MaximumEncodedBytes + 1);
        if (bytes.isEmpty() || bytes.size() > MaximumEncodedBytes)
        {
            error = "The selected image file is empty or exceeds the 32 MiB limit.";
            return false;
        }

        // Query dimensions before cv::imdecode can allocate the full image.
        QBuffer buffer;
        buffer.setData(bytes);
        if (!buffer.open(QIODevice::ReadOnly))
        {
            error = "The selected image could not be inspected.";
            return false;
        }

        QImageReader reader(&buffer);
        reader.setDecideFormatFromContent(true);
        const QSize dimensions = reader.size();
        if (!dimensions.isValid() ||
            dimensions.width() <= 0 || dimensions.height() <= 0 ||
            dimensions.width() > MaximumDimension ||
            dimensions.height() > MaximumDimension ||
            static_cast<qint64>(dimensions.width()) *
                static_cast<qint64>(dimensions.height()) > MaximumPixelCount)
        {
            error = "The selected image dimensions exceed the supported 8192-pixel edge or 40-megapixel limit.";
            return false;
        }

        try
        {
            cv::Mat encoded(1, static_cast<int>(bytes.size()), CV_8UC1,
                            const_cast<char*>(bytes.constData()));
            image = cv::imdecode(encoded, cv::IMREAD_COLOR);
        }
        catch (const cv::Exception& exception)
        {
            image.release();
            error = QString::fromLocal8Bit(exception.what());
            return false;
        }

        if (image.empty() ||
            image.cols <= 0 || image.rows <= 0 ||
            image.cols > MaximumDimension ||
            image.rows > MaximumDimension ||
            static_cast<qint64>(image.cols) *
                static_cast<qint64>(image.rows) > MaximumPixelCount)
        {
            image.release();
            error = "The selected file could not be decoded within the supported image limits.";
            return false;
        }
        return true;
    }
};
