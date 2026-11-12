#pragma once

#include "Adaptor/InputFrameInfo.h"

#include <QWidget>

class QLabel;

namespace adaptor
{

class AdaptorWindow final : public QWidget
{
public:
    explicit AdaptorWindow(QWidget* parent = nullptr);

    // Embeddable Adaptor panel displaying metadata prepared by InputFrameAdapter.
    void setInputFrameInfo(const InputFrameInfo& info);
    void clearInputFrameInfo();

private:
    void updateInputInformationLabels();

    QLabel* sourceValueLabel_ = nullptr;
    QLabel* sourceDisplayNameValueLabel_ = nullptr;
    QLabel* connectionValueLabel_ = nullptr;
    QLabel* sourceKindValueLabel_ = nullptr;
    QLabel* connectionKindValueLabel_ = nullptr;
    QLabel* sourceIdValueLabel_ = nullptr;
    QLabel* backendValueLabel_ = nullptr;
    QLabel* identityValueLabel_ = nullptr;
    QLabel* resolutionValueLabel_ = nullptr;
    QLabel* fpsValueLabel_ = nullptr;
    QLabel* pixelFormatValueLabel_ = nullptr;
    QLabel* colorSpaceValueLabel_ = nullptr;
    QLabel* frameNumberValueLabel_ = nullptr;
    QLabel* timestampValueLabel_ = nullptr;
    QLabel* implementationStatusLabel_ = nullptr;

    InputFrameInfo inputFrameInfo_;
};

} // namespace adaptor
