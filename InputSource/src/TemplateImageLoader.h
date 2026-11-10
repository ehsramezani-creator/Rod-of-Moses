#pragma once

#include <QByteArray>
#include <QFile>
#include <QIODevice>
#include <QFileDialog>
#include <QString>
#include <QWidget>

#include <opencv2/imgcodecs.hpp>

#include <limits>

class TemplateImageLoader final
{
public:
    static bool load(QWidget* parent, cv::Mat& image,
                     QString& selectedPath, QString& error)
    {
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

        const QByteArray bytes = file.readAll();
        if (bytes.isEmpty() ||
            bytes.size() > std::numeric_limits<int>::max())
        {
            error = "The selected image file is empty or too large.";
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
            error = QString::fromLocal8Bit(exception.what());
            return false;
        }

        if (image.empty())
        {
            error = "The selected file could not be decoded as an image.";
            return false;
        }
        return true;
    }
};
