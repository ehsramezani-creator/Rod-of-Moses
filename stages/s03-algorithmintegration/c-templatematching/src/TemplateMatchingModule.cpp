#include "TemplateMatching/TemplateMatchingModule.h"
#include "TemplateMatching/TemplateMatchingConnector.h"

#include <cmath>
#include <utility>

namespace templatematching
{
TemplateMatchingModule::TemplateMatchingModule()
{
    descriptor_.id = TemplateMatchingModuleId;
    descriptor_.displayName = "OpenCV Template Matching";
    descriptor_.moduleVersion = "1.0.0";
}

const algorithm_management::AlgorithmModuleDescriptor&
TemplateMatchingModule::descriptor() const noexcept
{
    return descriptor_;
}

bool TemplateMatchingModule::validateConfiguration(
    const algorithm_management::IAlgorithmConfiguration& configuration,
    std::string& error) const
{
    const auto* typed = dynamic_cast<const TemplateMatchingConfiguration*>(&configuration);
    if (!typed || typed->templateImage.empty() || typed->templateImage.type() != CV_8UC3 ||
        !std::isfinite(typed->acceptanceThreshold) ||
        typed->method < cv::TM_SQDIFF || typed->method > cv::TM_CCOEFF_NORMED)
    {
        error = "Template Matching requires a non-empty BGR8 template and valid OpenCV method/threshold.";
        return false;
    }
    error.clear();
    return true;
}

std::unique_ptr<algorithm_management::IAlgorithmSettingsPage>
TemplateMatchingModule::createSettingsPage() const
{
    // The application currently supplies the reference image through its
    // management window; no module-owned settings widget is required.
    return {};
}

std::shared_ptr<algorithm_connector::IAlgorithmConnector>
TemplateMatchingModule::createConnector(
    std::shared_ptr<const algorithm_management::IAlgorithmConfiguration> configuration) const
{
    const auto typed = std::dynamic_pointer_cast<const TemplateMatchingConfiguration>(
        std::move(configuration));
    if (!typed)
        return {};
    TemplateMatchingConfig config;
    config.templateImage = typed->templateImage.clone();
    config.method = typed->method;
    config.acceptanceThreshold = typed->acceptanceThreshold;
    return std::make_shared<TemplateMatchingConnector>(std::move(config));
}
} // namespace templatematching
