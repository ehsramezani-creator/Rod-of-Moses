#pragma once

#include "AlgorithmConnector/AlgorithmDispatcher.h"
#include "TemplateMatching/TemplateMatchingOutputV1.h"

#include <QLabel>
#include <QMetaObject>
#include <QObject>
#include <QPointer>

#include <memory>

class TemplateMatchingResultHandler final
{
public:
    static void install(algorithm_connector::AlgorithmDispatcher& dispatcher,
                        QObject* receiver, QLabel* resultLabel)
    {
        QPointer<QLabel> safeLabel(resultLabel);
        dispatcher.setResultHandler(
            [&dispatcher, receiver, safeLabel](
                const algorithm_connector::AlgorithmExecution& execution)
            {
                const auto result = execution.result;
                const auto output = execution.output;
                QMetaObject::invokeMethod(receiver,
                    [&dispatcher, safeLabel, result, output]()
                    {
                        if (!safeLabel ||
                            result.generation != dispatcher.currentGeneration())
                            return;

                        if (!result.succeeded)
                        {
                            safeLabel->setText(
                                QString("Template Matching failed: %1")
                                    .arg(QString::fromStdString(result.message)));
                            return;
                        }

                        const auto match =
                            std::dynamic_pointer_cast<const templatematching::TemplateMatchingOutputV1>(
                                output);
                        if (!match)
                        {
                            safeLabel->setText(
                                "Template Matching: invalid output payload");
                            return;
                        }

                        if (match->state == templatematching::TemplateMatchState::Matched)
                        {
                            const auto& rect = match->rectangle;
                            safeLabel->setText(
                                QString("Matched | frame %1 | score %2 | rect (%3, %4, %5, %6)")
                                    .arg(result.inputSequence).arg(match->score, 0, 'f', 3)
                                    .arg(rect.x).arg(rect.y).arg(rect.width).arg(rect.height));
                        }
                        else
                        {
                            safeLabel->setText(
                                QString("No match | frame %1 | best score %2")
                                    .arg(result.inputSequence).arg(match->score, 0, 'f', 3));
                        }
                    }, Qt::QueuedConnection);
            });
    }
};
