#include <QApplication>
#include <QDebug>
#include <QMessageBox>
#include <QMetaObject>
#include <QPointer>
#include <QPushButton>
#include <QThread>
#include <QTimer>

#include <memory>
#include <string>

#include "Adaptor/AdaptorWindow.h"
#include "Adaptor/S01ToS02ContractConsumer.h"
#include "Adaptor/S02ToS03FramePublisher.h"
#include "AlgorithmManagement/AlgorithmManagementWindow.h"
#include "AlgorithmManagement/AlgorithmManager.h"
#include "AlgorithmManagement/AlgorithmRegistry.h"
#include "TemplateMatching/TemplateMatchingModule.h"
#include "ApplicationRuntimeBridge.h"
#include "InputSource/MainWindowFactory.h"

#include <utility>

int main(int argc, char* argv[])
{
    QApplication app(argc, argv);

    adaptor::S01ToS02ContractConsumer s02Consumer;
    auto algorithmRegistry = std::make_shared<algorithm_management::AlgorithmRegistry>();
    std::string registrationError;
    if (!algorithmRegistry->registerModule(
            std::make_shared<templatematching::TemplateMatchingModule>(), registrationError))
    {
        QMessageBox::critical(nullptr, QStringLiteral("Algorithm registration failed"),
                              QString::fromStdString(registrationError));
        return 1;
    }
    algorithm_management::AlgorithmManager algorithmManager(algorithmRegistry);
    std::string activeSessionId;
    const auto configured = s02Consumer.configure(
        adaptor::ProcessingProfile{},
        adaptor::AlgorithmInputSpec{});
    if (!configured.succeeded())
    {
        QMessageBox::critical(
            nullptr,
            QStringLiteral("Adaptor initialization failed"),
            QString::fromStdString(configured.message));
        return 1;
    }

    auto adaptorPanelOwner = std::make_unique<adaptor::AdaptorWindow>();
    auto* adaptorPanel = adaptorPanelOwner.get();
    QPointer<adaptor::AdaptorWindow> adaptorPanelGuard(adaptorPanel);

    application::runtime::ApplicationRuntimeBridge runtimeBridge(
        [&s02Consumer, &algorithmManager, &activeSessionId, adaptorPanelGuard](
            const application::runtime::S01ToS02Event& event)
        {
            adaptor::S01ToS02ConsumerResult result;

            if (const auto* started =
                    std::get_if<adaptor::S01ToS02ContractConsumer::SessionStarted>(&event))
            {
                result = s02Consumer.beginSession(*started);
                if (result.succeeded())
                {
                    activeSessionId = started->sessionId;
                    (void)algorithmManager.beginSourceSession();
                }
                if (result.succeeded() && adaptorPanelGuard)
                {
                    QMetaObject::invokeMethod(
                        adaptorPanelGuard,
                        [adaptorPanelGuard]
                        {
                            if (adaptorPanelGuard)
                                adaptorPanelGuard->clearInputFrameInfo();
                        },
                        Qt::QueuedConnection);
                }
            }
            else if (const auto* frame =
                         std::get_if<adaptor::S01ToS02ContractConsumer::FrameAcquired>(&event))
            {
                result = s02Consumer.acceptFrame(*frame);
                if (result.succeeded())
                {
                    adaptor::NormalizedFrame normalizedFrame;
                    while (s02Consumer.tryGetNext(normalizedFrame))
                    {
                        // S02 owns normalization. Its publisher is the only
                        // adapter that converts Adaptor internals into the
                        // source-neutral S02-to-S03 contract consumed by S03.
                        auto contractFrame = adaptor::S02ToS03FramePublisher::publish(
                            normalizedFrame, activeSessionId);
                        if (!contractFrame)
                        {
                            qWarning() << "S02 could not publish a valid S02-to-S03 frame.";
                            continue;
                        }
                        (void)algorithmManager.submit(std::move(contractFrame));
                    }
                }
            }
            else if (const auto* ended =
                         std::get_if<adaptor::S01ToS02ContractConsumer::SessionEnded>(&event))
            {
                result = s02Consumer.endSession(*ended);
                if (result.succeeded())
                {
                    (void)algorithmManager.endSourceSession();
                    activeSessionId.clear();
                }
                if (result.succeeded() && adaptorPanelGuard)
                {
                    QMetaObject::invokeMethod(
                        adaptorPanelGuard,
                        [adaptorPanelGuard]
                        {
                            if (adaptorPanelGuard)
                                adaptorPanelGuard->clearInputFrameInfo();
                        },
                        Qt::QueuedConnection);
                }
            }

            if (!result.succeeded())
                return application::runtime::ConsumerDispatchResult::failure(result.message);

            const auto status = s02Consumer.status();
            if (adaptorPanelGuard && status.hasInputFrame)
            {
                const auto inputInfo = status.inputInfo;
                const auto temporalStats = status.temporalStats;
                QMetaObject::invokeMethod(
                    adaptorPanelGuard,
                    [adaptorPanelGuard, inputInfo, temporalStats]
                    {
                        if (adaptorPanelGuard)
                        {
                            adaptorPanelGuard->setInputFrameInfo(inputInfo);
                            adaptorPanelGuard->setTemporalStats(temporalStats);
                        }
                    },
                    Qt::QueuedConnection);
            }
            return application::runtime::ConsumerDispatchResult::success();
        });

    QThread bridgeThread;
    auto* bridgeWorker = new QObject();
    bridgeWorker->moveToThread(&bridgeThread);
    QTimer* bridgePump = nullptr;

    QObject::connect(&bridgeThread, &QThread::started, bridgeWorker, [&]()
    {
        bridgePump = new QTimer(bridgeWorker);
        bridgePump->setTimerType(Qt::PreciseTimer);
        bridgePump->setInterval(1);
        QObject::connect(bridgePump, &QTimer::timeout, bridgeWorker, [&]()
        {
            const auto report = runtimeBridge.dispatchPending();
            if (report.blocked)
            {
                bridgePump->stop();
                const auto message = QString::fromStdString(report.message);
                QMetaObject::invokeMethod(
                    &app,
                    [message]
                    {
                        QMessageBox::critical(
                            nullptr,
                            QStringLiteral("Stage communication error"),
                            message);
                    },
                    Qt::QueuedConnection);
            }
        });
        bridgePump->start();
    });
    QObject::connect(&bridgeThread, &QThread::finished,
        bridgeWorker, &QObject::deleteLater);
    bridgeThread.start();

    QWidget* inputSourceWindow = nullptr;
    std::unique_ptr<algorithm_management::AlgorithmManagementWindow> algorithmWindowOwner;
    QPointer<algorithm_management::AlgorithmManagementWindow> algorithmWindow;

    auto inputSourceHandle = input_source_ui::createMainWindow(
        [&]()
        {
            if (!algorithmWindow)
            {
                algorithmWindowOwner =
                    std::make_unique<algorithm_management::AlgorithmManagementWindow>(algorithmManager);
                algorithmWindow = algorithmWindowOwner.get();
            }

            algorithmWindow->show();
            algorithmWindow->raise();
            algorithmWindow->activateWindow();
        },
        [adaptorPanelGuard](bool active)
        {
            if (!adaptorPanelGuard)
                return;

            if (auto* resetButton = adaptorPanelGuard->resetButton())
                resetButton->setEnabled(active);

            if (active)
            {
                adaptorPanelGuard->show();
                adaptorPanelGuard->raise();
                adaptorPanelGuard->activateWindow();
            }
            else
            {
                adaptorPanelGuard->clearInputFrameInfo();
            }
        },
        runtimeBridge.producerHandler());

    inputSourceWindow = inputSourceHandle.window;
    inputSourceWindow->setAttribute(Qt::WA_DeleteOnClose);
    QObject::connect(
        inputSourceWindow,
        &QObject::destroyed,
        &app,
        [&app]() { app.quit(); });
    QObject::connect(
        adaptorPanel->resetButton(),
        &QPushButton::clicked,
        inputSourceWindow,
        [reset = inputSourceHandle.resetDownstreamHandoff]()
        {
            if (reset)
                reset();
        });

    inputSourceWindow->show();
    adaptorPanel->show();
    const int exitCode = app.exec();

    if (bridgeThread.isRunning())
    {
        QMetaObject::invokeMethod(
            bridgeWorker,
            [&]()
            {
                if (bridgePump)
                    bridgePump->stop();
            },
            Qt::BlockingQueuedConnection);
        bridgeThread.quit();
        bridgeThread.wait();
    }

    runtimeBridge.close();
    const auto finalDispatch = runtimeBridge.dispatchPending();
    if (finalDispatch.blocked)
        qWarning() << "Final S01-to-S02 dispatch did not drain:" << finalDispatch.message.c_str();

    return exitCode;
}
