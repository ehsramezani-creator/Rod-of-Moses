#pragma once

#include "AlgorithmManagement/IAlgorithmModule.h"
#include "TemplateMatching/TemplateMatchingConfig.h"

namespace templatematching
{
inline constexpr const char* TemplateMatchingModuleId = "opencv.template-matching";

class TemplateMatchingConfiguration final : public algorithm_management::IAlgorithmConfiguration
{
public:
    explicit TemplateMatchingConfiguration(cv::Mat image, int method = cv::TM_SQDIFF_NORMED,
                                           double threshold = 0.05)
        : templateImage(image.clone()), method(method), acceptanceThreshold(threshold) {}

    std::string_view typeId() const noexcept override { return TemplateMatchingModuleId; }
    std::uint32_t schemaVersion() const noexcept override { return 1; }

    cv::Mat templateImage;
    int method;
    double acceptanceThreshold;
};

class TemplateMatchingModule final : public algorithm_management::IAlgorithmModule
{
public:
    TemplateMatchingModule();
    const algorithm_management::AlgorithmModuleDescriptor& descriptor() const noexcept override;
    bool validateConfiguration(const algorithm_management::IAlgorithmConfiguration& configuration,
                               std::string& error) const override;
    std::unique_ptr<algorithm_management::IAlgorithmSettingsPage> createSettingsPage() const override;
    std::shared_ptr<algorithm_connector::IAlgorithmConnector> createConnector(
        std::shared_ptr<const algorithm_management::IAlgorithmConfiguration> configuration) const override;
private:
    algorithm_management::AlgorithmModuleDescriptor descriptor_;
};
} // namespace templatematching
