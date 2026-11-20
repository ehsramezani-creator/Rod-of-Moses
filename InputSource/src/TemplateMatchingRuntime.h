#pragma once

#include "AlgorithmConnector/AlgorithmDispatcher.h"
#include "TemplateMatching/TemplateMatchingConnector.h"
#include "TemplateMatchingResultHandler.h"

#include <QLabel>
#include <QObject>
#include <QString>

#include <memory>
#include <utility>

class TemplateMatchingRuntime final
{
public:
    static bool replace(
        const std::shared_ptr<algorithm_connector::AlgorithmDispatcher>& dispatcher,
        std::shared_ptr<templatematching::TemplateMatchingConnector>& activeConnector,
        cv::Mat templateImage,
        QObject* receiver,
        QLabel* resultLabel,
        QString& error)
    {
        if (!dispatcher)
        {
            error = "Algorithm dispatcher is not available.";
            return false;
        }
        if (activeConnector)
        {
            dispatcher->endSourceSession();
            dispatcher->stop();
            if (!dispatcher->removeConnector(activeConnector->descriptor().id))
            {
                error = "Could not remove the stopped Template Matching connector.";
                return false;
            }
            activeConnector.reset();
        }

        templatematching::TemplateMatchingConfig config;
        config.templateImage = std::move(templateImage);
        auto candidate =
            std::make_shared<templatematching::TemplateMatchingConnector>(std::move(config));

        TemplateMatchingResultHandler::install(dispatcher, receiver, resultLabel);
        const auto id = candidate->descriptor().id;
        if (!dispatcher->addConnector(candidate))
        {
            error = "Could not register the new Template Matching connector.";
            return false;
        }
        if (!dispatcher->start())
        {
            dispatcher->removeConnector(id);
            error = "The new Template Matching connector could not be initialized.";
            return false;
        }

        activeConnector = std::move(candidate);
        return true;
    }
};
