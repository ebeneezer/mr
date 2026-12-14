#include "app/services/MRGdbSession.hpp"

#include <chrono>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <thread>

int main(int argc, char **argv) {
    if (argc != 5) return 2;
    const std::string program = argv[1], source = argv[2], condition = argv[4];
    const int line = std::stoi(argv[3]);
    auto &workers = mr::coprocessor::globalCoprocessor();
    MRGdbSession session;
    bool started = false, finished = false, breakpoint = false, confirmed = false;
    MRGdbEvent selected;
    std::vector<MRGdbEvent> stops;
    workers.setResultHandler([&](const mr::coprocessor::Result &result) {
        auto *payload = dynamic_cast<const mr::coprocessor::GdbEventPayload *>(result.payload.get());
        if (!payload) return;
        const MRGdbEvent &event = payload->event;
        switch (event.kind) {
        case MRGdbEventKind::Started: started = true; break;
        case MRGdbEventKind::Finished: finished = true; break;
        case MRGdbEventKind::Threads: selected = event; break;
        case MRGdbEventKind::Stopped: stops.push_back(event); break;
        case MRGdbEventKind::Breakpoints:
            for (const auto &bp : event.breakpoints) {
                std::cout << "BREAKPOINT " << bp.number << ' ' << bp.file << ':' << bp.line << " condition=" << bp.condition << '\n';
                if (bp.line == line && bp.file == source) {
                    breakpoint = true;
                    confirmed = bp.condition == condition;
                }
            }
            break;
        default: break;
        }
        if (!event.text.empty()) std::cout << "EVENT " << int(event.kind) << ' ' << event.text << '\n';
    });
    std::cout << std::unitbuf;
    auto waitFor = [&](const auto &ready, const char *stage) {
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(15);
        while (!ready() && !finished && std::chrono::steady_clock::now() < deadline) {
            static_cast<void>(workers.pump(64));
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        if (!ready()) throw std::runtime_error(stage);
    };
    auto send = [&](MRGdbCommandKind kind) {
        MRGdbCommand command(kind);
        command.threadId = selected.threadId;
        command.stopGeneration = selected.stopGeneration;
        command.contextGeneration = selected.contextGeneration;
        command.file = source;
        command.line = line;
        if (kind == MRGdbCommandKind::SetBreakpointAssert) command.text = condition;
        if (!session.send(std::move(command))) throw std::runtime_error("MR rejected command");
    };
    int status = 1;
    try {
        std::string error;
        if (!session.start(program, source, 501, error)) throw std::runtime_error(error);
        waitFor([&] { return started; }, "session start");
        send(MRGdbCommandKind::ToggleBreakpoint);
        waitFor([&] { return breakpoint; }, "source breakpoint unresolved");
        if (!MRGdbSession::supportsBreakpointAssertions) {
            MRGdbCommand assertion(MRGdbCommandKind::SetBreakpointAssert);
            assertion.file = source;
            assertion.line = line;
            assertion.text = "1 == 0";
            if (session.send(assertion)) throw std::runtime_error("accepted disabled assertion");
            assertion.kind = MRGdbCommandKind::AddBreakpoint;
            if (session.send(assertion)) throw std::runtime_error("restored disabled assertion");
            std::cout << "PASS disabled breakpoint assertion commands\n";
        }
        if (!condition.empty()) {
            send(MRGdbCommandKind::SetBreakpointAssert);
            waitFor([&] { return confirmed; }, "condition unconfirmed");
        }
        send(MRGdbCommandKind::ContinueExecution);
        std::vector<int> hits;
        std::vector<std::string> hitThreads;
        const bool expectStep = !condition.empty() || !MRGdbSession::supportsBreakpointAssertions;
        bool stepped = false;
        for (std::size_t i = 0; i < 9; ++i) {
            waitFor([&] { return stops.size() > i; }, "execution did not stop");
            const MRGdbEvent stop = stops[i];
            if (stop.text == "exited-normally") {
                const std::vector<int> expected = condition.empty() ? std::vector<int>{1, 2, 3, 4} : std::vector<int>{3};
                if (hits != expected || (expectStep && !stepped))
                    throw std::runtime_error("wrong hit sequence or missing source step");
                // The driver calls once, joins a worker that calls twice, then calls again.
                if (condition.empty() && (hitThreads[0] != hitThreads[3] || hitThreads[1] != hitThreads[2] ||
                                          hitThreads[0] == hitThreads[1]))
                    throw std::runtime_error("source pane did not follow the worker and return to the caller");
                status = 0;
                break;
            }
            if (stop.text == "breakpoint-hit" || stop.text == "end-stepping-range") {
                waitFor([&] { return selected.stopGeneration == stop.stopGeneration && !selected.threadId.empty(); },
                        "MR did not publish the stopped thread context");
                if (selected.variablesThreadId != selected.threadId || selected.watchesThreadId != selected.threadId)
                    throw std::runtime_error("default variable or watch thread differs from the source thread");
            }
            if (stop.text == "end-stepping-range" && expectStep && !stepped &&
                stop.file == source && stop.line != line && stop.line > 0) {
                stepped = true;
                std::cout << "STEP " << stop.file << ':' << stop.line << '\n';
            } else if (stop.text == "breakpoint-hit" && stop.line == line && stop.file == source) {
                std::ifstream calls("calls");
                int ordinal = 0, value = 0, last = -1;
                while (calls >> value) { ++ordinal; last = value; }
                hits.push_back(ordinal);
                hitThreads.push_back(selected.threadId);
                std::cout << "HIT call=" << ordinal << " input=" << last << " thread=" << selected.threadId << '\n';
                if (!condition.empty() && (ordinal != 3 || last != 48))
                    throw std::runtime_error("wrong thread or value at conditional stop");
                if (expectStep && !stepped && ordinal == 3) {
                    send(MRGdbCommandKind::StepOver);
                    continue;
                }
            } else throw std::runtime_error("unexpected stop: " + stop.text);
            send(MRGdbCommandKind::ContinueExecution);
        }
    } catch (const std::exception &e) {
        std::cerr << "FAIL: " << e.what() << '\n';
    }
    session.stop();
    workers.shutdown(true);
    const auto telemetry = workers.telemetrySnapshot(16);
    std::cout << "WORKERS " << telemetry.createdCount << " created, " << telemetry.finishedCount << " finished\n";
    if (session.active() || telemetry.createdCount != 1 || telemetry.finishedCount != 1) return 1;
    return status;
}
