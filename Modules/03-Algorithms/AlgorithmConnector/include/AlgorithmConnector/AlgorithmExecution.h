#pragma once

#include "AlgorithmConnector/AlgorithmResult.h"
#include "AlgorithmConnector/IAlgorithmOutput.h"

#include <memory>

namespace algorithm_connector
{

// Owns common execution metadata and its optional typed algorithm payload.
struct AlgorithmExecution final
{
    AlgorithmResult result;
    std::shared_ptr<const IAlgorithmOutput> output;
};

} // namespace algorithm_connector
