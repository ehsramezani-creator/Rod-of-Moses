#include "WindowsWorkerProcess.h"

#ifdef _WIN32

#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>

namespace
{
void check(bool condition, const char* message)
{
    if (!condition)
    {
        std::cerr << "FAILED: " << message << '\n';
        std::exit(EXIT_FAILURE);
    }
}
}

int wmain(int argc, wchar_t** argv)
{
    if (argc != 2)
        return 2;

    const std::wstring helperPath = argv[1];
    std::string error;
    DWORD exitCode = 0;

    captureipc::WindowsWorkerProcess cleanExit;
    check(cleanExit.launch(helperPath, {L"--exit", L"23"}, L"", error),
          "contained helper process launches");
    check(cleanExit.state() == captureipc::WorkerProcessState::Running,
          "launched process enters Running state");
    check(cleanExit.waitForExit(std::chrono::seconds(5), &exitCode, error),
          "clean helper process exits before deadline");
    check(exitCode == 23, "worker exit code is observed");
    check(cleanExit.state() == captureipc::WorkerProcessState::Reaped,
          "confirmed exit enters Reaped state");

    captureipc::WindowsWorkerProcess blocked;
    check(blocked.launch(helperPath, {L"--hang", L"0"}, L"", error),
          "blocking helper process launches");
    check(!blocked.waitForExit(std::chrono::milliseconds(20), nullptr, error),
          "wait deadline does not block indefinitely");
    check(blocked.state() == captureipc::WorkerProcessState::Running,
          "ordinary wait timeout preserves the live process handle");
    check(blocked.terminateAndWait(std::chrono::seconds(5), 0xE001, error),
          "Job Object termination is followed by confirmed process exit");
    check(blocked.state() == captureipc::WorkerProcessState::Reaped,
          "terminated process is reaped");

    captureipc::WindowsWorkerProcess invalid;
    check(!invalid.launch(L"Z:\\missing\\InputSourceWorker.exe", {}, L"", error),
          "missing executable fails closed");
    check(invalid.state() == captureipc::WorkerProcessState::Failed,
          "failed launch is not marked running");

    std::cout << "All CaptureWorkerProcess tests passed.\n";
    return EXIT_SUCCESS;
}

#endif
