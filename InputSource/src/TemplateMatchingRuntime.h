#pragma once

#include "AlgorithmConnector/AlgorithmDispatcher.h"
#include "TemplateMatching/TemplateMatchingConnector.h"
#include "TemplateMatchingResultHandler.h"

#include <QLabel>
#include <QObject>
#include <QString>

#include <memory>
#include <string>
#include <utility>

class TemplateMatchingRuntime final
{
public:
    using Connector = templatematching::TemplateMatchingConnector;

    static std::shared_ptr<Connector> createCandidate(cv::Mat templateImage)
    {
        templatematching::TemplateMatchingConfig config;
        config.templateImage = std::move(templateImage);
        return std::make_shared<Connector>(std::move(config));
    }

    // Must run only after dispatcher workers have been stopped and joined.
    static bool stopAndRemove(
        const std::shared_ptr<algorithm_connector::AlgorithmDispatcher>& dispatcher,
        const std::string& connectorId,
        bool endSession,
        QString& error,
        bool& sessionEnded)
    {
        if (!dispatcher)
        {
            error = "Algorithm dispatcher is not available.";
            return false;
        }

        sessionEnded = false;
        if (endSession)
        {
            dispatcher->endSourceSession();
            sessionEnded = true;
        }

        dispatcher->stop();
        if (!dispatcher->removeConnector(connectorId))
        {
            error = "Could not remove the stopped Template Matching connector.";
            return false;
        }
        return true;
    }

    // Qt object connections and result-handler installation remain GUI-thread work.
    static void installResultHandler(
        const std::shared_ptr<algorithm_connector::AlgorithmDispatcher>& dispatcher,
        QObject* receiver,
        QLabel* resultLabel)
    {
        TemplateMatchingResultHandler::install(dispatcher, receiver, resultLabel);
    }

    // Run on the lifecycle worker: connector initialization can execute user/module code.
    static bool addAndStart(
        const std::shared_ptr<algorithm_connector::AlgorithmDispatcher>& dispatcher,
        const std::shared_ptr<Connector>& candidate,
        bool beginSession,
        QString& error,
        bool& sessionBegun)
    {
        sessionBegun = false;
        if (!dispatcher || !candidate)
        {
            error = "Dispatcher or Template Matching connector is unavailable.";
            return false;
        }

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

        if (beginSession)
        {
            try
            {
                dispatcher->beginSourceSession();
                sessionBegun = true;
            }
            catch (...)
            {
                dispatcher->stop();
                dispatcher->removeConnector(id);
                throw;
            }
        }
        return true;
    }
};
