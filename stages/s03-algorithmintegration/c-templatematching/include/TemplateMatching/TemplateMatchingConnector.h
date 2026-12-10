#pragma once

#include "AlgorithmConnector/IAlgorithmConnector.h"
#include "TemplateMatching/TemplateMatchingConfig.h"

#include <opencv2/core.hpp>

#include <atomic>

namespace templatematching
{

class TemplateMatchingConnector final : public algorithm_connector::IAlgorithmConnector
{
public:
    explicit TemplateMatchingConnector(TemplateMatchingConfig config);

    const algorithm_connector::AlgorithmDescriptor& descriptor() const noexcept override;
    bool initialize() override;
    bool supportsCooperativeCancellation() const noexcept override;
    algorithm_connector::AlgorithmExecution process(
        const algorithm_connector::AlgorithmInput& input) override;
    algorithm_connector::AlgorithmExecution process(
        const algorithm_connector::AlgorithmInput& input,
        const algorithm_connector::AlgorithmExecutionContext& context) override;
    void shutdown() noexcept override;
    algorithm_connector::AlgorithmStatus status() const noexcept override;

private:
    static bool isSupportedMethod(int method) noexcept;
    static bool isLowerScoreBetter(int method) noexcept;
    algorithm_connector::AlgorithmExecution failure(const char* message) const;

    TemplateMatchingConfig config_;
    cv::Mat templateImage_;
    algorithm_connector::AlgorithmDescriptor descriptor_;
    std::atomic<algorithm_connector::AlgorithmState> state_{
        algorithm_connector::AlgorithmState::Stopped};
};

} // namespace templatematching
