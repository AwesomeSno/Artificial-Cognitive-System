#include "camera.hpp"
#include "console_input.hpp"
#include "mind.hpp"

#include <atomic>
#include <chrono>
#include <csignal>
#include <iomanip>
#include <iostream>
#include <opencv2/highgui.hpp>
#include <sstream>
#include <string>
#include <thread>

namespace {

constexpr const char* kWindowName = "NS_AI - Body & Mind (Phase 3)";
constexpr const char* kDefaultMindFile = "mind.nsai";
constexpr int kMaxStartupEmptyFrames = 30;
constexpr int kMaxStreamFailures = 10;

std::atomic<bool> g_signalStopRequested{false};
static_assert(std::atomic<bool>::is_always_lock_free,
              "Atomic flag used in signal handler must be lock-free");

extern "C" void handleShutdownSignal(int /*sig*/) {
    g_signalStopRequested.store(true, std::memory_order_relaxed);
}

void installSignalHandlers() {
    struct sigaction sa{};
    sa.sa_handler = handleShutdownSignal;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = 0;
    sigaction(SIGINT, &sa, nullptr);
    sigaction(SIGTERM, &sa, nullptr);
}

void printHelp() {
    std::cout << "Available commands:\n"
              << "  /help                           - Show this list of commands\n"
              << "  /link <w1> <w2>                 - Link two concepts (creates them if needed)\n"
              << "  /teach <subj> <rel> <obj>       - Teach a directional fact\n"
              << "  /facts [word]                   - List all facts or facts about a word\n"
              << "  /unteach <subj> <rel> <obj>     - Remove a directional fact\n"
              << "  /wrong                          - Flip class of the last typed sentence\n"
              << "  /cues                           - List learned intent cues\n"
              << "  /activate <word>                - Spread activation from a concept\n"
              << "  /tick [n]                       - Advance time by n ticks (default 1)\n"
              << "  /save [path]                    - Save the mind to current file or path\n"
              << "  /mind                           - Print current concepts, labels, links, facts, cues\n"
              << "  /quit                           - Exit the program cleanly\n";
}

bool parsePositiveTickCount(const std::string& raw, int maxAllowed, int& outCount) {
    if (raw.empty()) {
        return false;
    }
    try {
        std::size_t pos = 0;
        const int value = std::stoi(raw, &pos);
        if (pos != raw.size() || value <= 0 || value > maxAllowed) {
            return false;
        }
        outCount = value;
        return true;
    } catch (const std::exception&) {
        return false;
    }
}

void printStatementAction(const StatementActionResult& action) {
    std::cout << std::fixed << std::setprecision(2);
    switch (action.status) {
        case StatementActionResult::Status::Taught:
            std::cout << "[Mind] Taught: " << action.subject << " " << action.relation
                      << " " << action.object << " (strength " << action.strength << ")\n";
            break;
        case StatementActionResult::Status::Strengthened:
            std::cout << "[Mind] Strengthened: " << action.subject << " " << action.relation
                      << " " << action.object << " (strength " << action.strength << ")\n";
            break;
        case StatementActionResult::Status::SameSubjectAndObject:
            std::cout << "[Mind] Cannot teach a fact where subject and object are the same (\""
                      << action.subject << "\").\n";
            break;
        case StatementActionResult::Status::NotThreeWords:
            std::cout << "[Mind] I can only store 3-word statements (subject relation object) for now, so I did not store that.\n";
            break;
    }
}

void printQuestionReply(const QuestionReply& reply) {
    std::cout << std::fixed << std::setprecision(2);
    auto printExtraIfAny = [&]() {
        if (reply.extraCount > 0) {
            std::cout << "Mind: (and " << reply.extraCount << " more - use /facts "
                      << reply.topicOrFirstThing << ")\n";
        }
    };

    switch (reply.kind) {
        case QuestionReply::Kind::TooManyRelations:
            std::cout << "Mind: I can only handle one relation word in a question for now.\n";
            break;
        case QuestionReply::Kind::TooManyThings:
            std::cout << "Mind: That has too many things in it for me. Try asking about one or two things at a time.\n";
            break;
        case QuestionReply::Kind::NoThingsWithTopic:
            std::cout << "Mind: I don't know anything about " << reply.topicOrFirstThing
                      << " yet. You can teach me with a 3-word statement: subject relation object.\n";
            break;
        case QuestionReply::Kind::NoThingsNoTopic:
            std::cout << "Mind: I don't know about that yet.\n";
            break;
        case QuestionReply::Kind::OneThingNoMatch:
            std::cout << "Mind: I don't know that about " << reply.topicOrFirstThing << " yet.\n";
            break;
        case QuestionReply::Kind::OneThingMatches:
            for (const FactView& f : reply.shownFacts) {
                std::cout << "Mind: " << f.subject << " " << f.relation << " " << f.object
                          << ". (" << f.strength << ")\n";
            }
            printExtraIfAny();
            break;
        case QuestionReply::Kind::TwoThingsDirect:
            for (const FactView& f : reply.shownFacts) {
                std::cout << "Mind: Yes - " << f.subject << " " << f.relation << " " << f.object
                          << ". (" << f.strength << ")\n";
            }
            printExtraIfAny();
            break;
        case QuestionReply::Kind::TwoThingsReverse:
            for (const FactView& f : reply.shownFacts) {
                std::cout << "Mind: Not quite - I only know it the other way round: "
                          << f.subject << " " << f.relation << " " << f.object
                          << ". (" << f.strength << ")\n";
            }
            printExtraIfAny();
            break;
        case QuestionReply::Kind::TwoThingsNoMatch:
            std::cout << "Mind: I don't know that yet.\n";
            break;
    }
}

void saveAndReport(const Mind& mind, const std::string& targetPath) {
    const SaveResult res = mind.saveToFile(targetPath);
    if (res.ok) {
        std::cout << "[Mind] Saved " << mind.conceptCount() << " concepts, "
                  << mind.linkCount() << " links, "
                  << mind.factCount() << " facts, "
                  << mind.cueCount() << " cues (tick " << mind.currentTick()
                  << ") to " << res.absolutePath << "\n";
    } else {
        std::cerr << "[Mind Error] Failed to save mind to " << res.absolutePath
                  << ": " << res.errorMessage << "\n";
    }
}

void handleCommand(const std::string& line,
                   Mind& mind,
                   const std::string& currentMindPath,
                   bool& shouldQuit) {
    std::istringstream iss(line);
    std::string cmd;
    iss >> cmd;

    if (cmd == "/quit") {
        std::cout << "Shutting down...\n";
        shouldQuit = true;
    } else if (cmd == "/help") {
        printHelp();
    } else if (cmd == "/mind") {
        mind.printMind(std::cout);
    } else if (cmd == "/save") {
        std::string targetPath;
        std::string extra;
        if (iss >> targetPath) {
            if (iss >> extra) {
                std::cout << "Usage: /save [path]\n";
                return;
            }
            saveAndReport(mind, targetPath);
        } else {
            saveAndReport(mind, currentMindPath);
        }
    } else if (cmd == "/teach") {
        std::string rest;
        std::getline(iss, rest);
        const TeachResult res = mind.teachFact(rest);
        switch (res.status) {
            case TeachResult::Status::Taught:
                std::cout << std::fixed << std::setprecision(2)
                          << "[Mind] Taught: " << res.subject << " " << res.relation
                          << " " << res.object << " (strength " << res.strength << ")\n";
                break;
            case TeachResult::Status::Strengthened:
                std::cout << std::fixed << std::setprecision(2)
                          << "[Mind] Strengthened: " << res.subject << " " << res.relation
                          << " " << res.object << " (strength " << res.strength << ")\n";
                break;
            case TeachResult::Status::SameSubjectAndObject:
                std::cout << "[Mind] Cannot teach a fact where subject and object are the same (\""
                          << res.subject << "\").\n";
                break;
            case TeachResult::Status::InvalidArgs:
                std::cout << "Usage: /teach <subject> <relation> <object>\n";
                break;
        }
    } else if (cmd == "/facts") {
        std::string word;
        std::string extra;
        if (iss >> word && (iss >> extra)) {
            std::cout << "Usage: /facts [word]\n";
            return;
        }
        const FactsQueryResult res = mind.queryFacts(word);
        if (!res.found) {
            std::cout << "[Mind] Unknown word \"" << res.filterWord
                      << "\" (no concept created).\n";
            return;
        }
        if (res.facts.empty()) {
            std::cout << "(no facts)\n";
            return;
        }
        std::cout << std::fixed << std::setprecision(2);
        for (const FactView& f : res.facts) {
            std::cout << f.subject << " " << f.relation << " " << f.object
                      << " (" << f.strength << ")\n";
        }
    } else if (cmd == "/unteach") {
        std::string rest;
        std::getline(iss, rest);
        const UnteachResult res = mind.unteachFact(rest);
        switch (res.status) {
            case UnteachResult::Status::Removed:
                std::cout << "[Mind] Removed fact: " << res.subject << " "
                          << res.relation << " " << res.object << "\n";
                break;
            case UnteachResult::Status::NotFound:
                std::cout << "[Mind] No such fact.\n";
                break;
            case UnteachResult::Status::InvalidArgs:
                std::cout << "Usage: /unteach <subject> <relation> <object>\n";
                break;
        }
    } else if (cmd == "/wrong") {
        std::string extra;
        if (iss >> extra) {
            std::cout << "Usage: /wrong\n";
            return;
        }
        const CorrectionResult res = mind.flipAndReapplyLastSentence();
        if (!res.corrected) {
            std::cout << "[Mind] Nothing to correct yet.\n";
            return;
        }
        if (res.undo.status == UndoReport::Status::Undone) {
            std::cout << "[Mind] Undid the stored fact: " << res.undo.subject << " "
                      << res.undo.relation << " " << res.undo.object << ".\n";
        } else if (res.undo.status == UndoReport::Status::Invalidated) {
            std::cout << "[Mind] (I could not undo what I stored earlier because the mind changed since - use /unteach if needed.)\n";
        }
        std::cout << "[Mind] Corrected: that sentence now counts as a "
                  << (res.nowAsking ? "question" : "statement") << ".\n";
        if (res.nowAsking) {
            printQuestionReply(res.questionReply);
        } else {
            printStatementAction(res.statementAction);
        }
    } else if (cmd == "/cues") {
        std::string extra;
        if (iss >> extra) {
            std::cout << "Usage: /cues\n";
            return;
        }
        const std::vector<CueView> cues = mind.listCues();
        if (cues.empty()) {
            std::cout << "(no cues yet)\n";
            return;
        }
        std::cout << std::fixed << std::setprecision(2);
        for (const CueView& cue : cues) {
            std::cout << "  " << (cue.slot == CueSlot::First ? "first" : "last")
                      << " \"" << cue.word << "\" s=" << cue.s << " q=" << cue.q
                      << " lean=" << cue.lean << "\n";
        }
    } else if (cmd == "/tick") {
        int count = 1;
        std::string arg;
        std::string extra;
        if (iss >> arg) {
            if ((iss >> extra) || !parsePositiveTickCount(arg, mind.maxTickAmount(), count)) {
                std::cout << "Usage: /tick [n]\n";
                return;
            }
        }

        const TickResult res = mind.advanceTicks(count);
        for (const ForgottenLink& f : res.forgottenLinks) {
            std::cout << "[Mind] Forgot link: " << f.word1 << " <-> " << f.word2 << "\n";
        }
        for (const ForgottenFact& f : res.forgottenFacts) {
            std::cout << "[Mind] Forgot fact: " << f.subject << " "
                      << f.relation << " " << f.object << "\n";
        }
        std::cout << "[Mind] Advanced time by " << res.ticksAdvanced
                  << " ticks (now tick " << res.currentTick << "). Forgot "
                  << res.forgottenLinks.size() << " links, "
                  << res.forgottenFacts.size() << " facts.\n";
    } else if (cmd == "/link") {
        std::string w1;
        std::string w2;
        std::string extra;
        if (!(iss >> w1 >> w2) || (iss >> extra)) {
            std::cout << "Usage: /link <word1> <word2>\n";
            return;
        }

        const LinkResult res = mind.linkWords(w1, w2);
        switch (res.status) {
            case LinkResult::Status::Created:
                std::cout << std::fixed << std::setprecision(2)
                          << "[Mind] Created link: \"" << res.word1 << "\" <-> \"" << res.word2
                          << "\" (strength: " << res.strength << ")\n";
                break;
            case LinkResult::Status::Updated:
                std::cout << std::fixed << std::setprecision(2)
                          << "[Mind] Updated link: \"" << res.word1 << "\" <-> \"" << res.word2
                          << "\" (strength: " << res.strength << ")\n";
                break;
            case LinkResult::Status::SelfLink:
                std::cout << "[Mind] Cannot link \"" << res.word1 << "\" to itself.\n";
                break;
            case LinkResult::Status::EmptyInput:
                std::cout << "Usage: /link <word1> <word2>\n";
                break;
        }
    } else if (cmd == "/activate") {
        std::string word;
        std::string extra;
        if (!(iss >> word) || (iss >> extra)) {
            std::cout << "Usage: /activate <word>\n";
            return;
        }

        const ActivateResult res = mind.activate(word);
        if (!res.found) {
            std::cout << "[Mind] Unknown word \"" << res.startWord
                      << "\" (no concept created).\n";
            return;
        }

        std::cout << "[Mind] Activation from \"" << res.startWord << "\":\n";
        if (res.activated.empty()) {
            std::cout << "  (no connections)\n";
            return;
        }

        std::cout << std::fixed << std::setprecision(2);
        for (const ActivatedConcept& item : res.activated) {
            std::cout << "  " << item.word << " = " << item.energy << "\n";
        }
    } else {
        std::cout << "Unknown command: " << cmd << " (type /help for commands)\n";
    }
}

void handleTextLine(const std::string& line,
                    Mind& mind,
                    const std::string& currentMindPath,
                    bool& shouldQuit) {
    if (line.empty()) {
        return;
    }

    if (line[0] == '/') {
        handleCommand(line, mind, currentMindPath, shouldQuit);
        return;
    }

    if (Mind::tokenize(line).empty()) {
        return;
    }

    // [TEXT INPUT] Phase 3: 1 tick + decay, observeWord, optional link learning, and intent.
    const LearnResult res = mind.learnFromLine(line);
    for (const ForgottenLink& f : res.forgottenLinks) {
        std::cout << "[Mind] Forgot link: " << f.word1 << " <-> " << f.word2 << "\n";
    }
    for (const ForgottenFact& f : res.forgottenFacts) {
        std::cout << "[Mind] Forgot fact: " << f.subject << " "
                  << f.relation << " " << f.object << "\n";
    }
    for (const ObserveResult& obs : res.observed) {
        std::cout << "[Mind] " << (obs.created ? "Created" : "Found")
                  << " concept #" << obs.conceptId << " for \"" << obs.normalizedWord << "\""
                  << " (total concepts: " << obs.totalConcepts << ")\n";
    }
    if (res.ranLinkLearning) {
        std::cout << "[Mind] Learned: " << res.newLinks << " new links, "
                  << res.strengthenedLinks << " strengthened.\n";
    }
    if (res.classified) {
        std::cout << std::fixed << std::setprecision(2);
        if (res.isAsking) {
            std::cout << "[Mind] Took that as a question (score " << res.intentScore << ").\n";
            printQuestionReply(res.questionReply);
        } else {
            std::cout << "[Mind] Took that as a statement (score " << res.intentScore << ").\n";
            printStatementAction(res.statementAction);
        }
    }
}

} // namespace

int main(int argc, char* argv[]) {
    installSignalHandlers();

    int cameraIndex = 0;
    bool useCamera = true;
    std::string mindFilePath = kDefaultMindFile;

    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--no-camera") {
            useCamera = false;
        } else if (arg == "--mind") {
            if (i + 1 >= argc) {
                std::cerr << "[Error] Missing file path after --mind.\n";
                return 1;
            }
            mindFilePath = argv[++i];
        } else {
            try {
                std::size_t pos = 0;
                cameraIndex = std::stoi(arg, &pos);
                if (pos != arg.size()) {
                    throw std::invalid_argument("trailing characters");
                }
            } catch (const std::exception&) {
                std::cerr << "[Error] Invalid argument '" << arg
                          << "'. Expected a camera index, --no-camera, or --mind <path>.\n";
                return 1;
            }
        }
    }

    Camera camera;
    if (useCamera) {
        if (!camera.open(cameraIndex)) {
            return 1;
        }
        cv::namedWindow(kWindowName, cv::WINDOW_AUTOSIZE);
    }

    MindSettings settings;
    Mind mind(settings);

    const LoadResult loadRes = mind.loadFromFile(mindFilePath);
    switch (loadRes.status) {
        case LoadResult::Status::Loaded:
            std::cout << "[Mind] Loaded " << mind.conceptCount() << " concepts, "
                      << mind.linkCount() << " links, "
                      << mind.factCount() << " facts, "
                      << mind.cueCount() << " cues (tick " << mind.currentTick()
                      << ") from " << loadRes.absolutePath << ".\n";
            break;
        case LoadResult::Status::NotFound:
            std::cout << "[Mind] No saved mind at " << loadRes.absolutePath
                      << ". Starting empty.\n";
            break;
        case LoadResult::Status::InvalidFile:
            std::cerr << "[Mind Error] Failed to load " << loadRes.absolutePath
                      << ": " << loadRes.errorMessage << "\n";
            if (!loadRes.renamedPath.empty()) {
                std::cerr << "[Mind] Renamed unreadable file to " << loadRes.renamedPath
                          << ". Starting with an empty mind.\n";
            } else {
                std::cerr << "[Mind] Starting with an empty mind.\n";
            }
            break;
    }

    ConsoleInput console;
    console.start();

    std::cout << "NS_AI Phase 3 - Step 10 (Replies) started.\n"
              << "Type text, /wrong, /cues, /teach, /facts, /unteach, /link, /activate, /tick [n], /save [path], /mind, or /quit.\n"
              << "> " << std::flush;

    bool shouldQuit = false;
    bool hasReceivedFrame = false;
    int consecutiveFailures = 0;

    while (!shouldQuit) {
        if (g_signalStopRequested.load(std::memory_order_relaxed)) {
            std::cout << "\nSignal received. Shutting down...\n";
            shouldQuit = true;
            break;
        }

        if (useCamera) {
            // 1. Vision input
            cv::Mat frame;
            if (camera.grab(frame)) {
                hasReceivedFrame = true;
                consecutiveFailures = 0;

                // [VISION INPUT] Future phases plug perception/vision processing here.
                cv::imshow(kWindowName, frame);
            } else {
                ++consecutiveFailures;
                const int limit = hasReceivedFrame ? kMaxStreamFailures : kMaxStartupEmptyFrames;
                if (consecutiveFailures >= limit) {
                    std::cerr << "\n[Camera Error] Camera feed unavailable (unplugged or blocked). "
                              << "Shutting down cleanly.\n";
                    shouldQuit = true;
                    break;
                }
            }

            // 2. Window & keyboard events
            const int key = cv::waitKey(1);
            if (key == 'q' || key == 'Q') {
                shouldQuit = true;
                break;
            }
            if (cv::getWindowProperty(kWindowName, cv::WND_PROP_VISIBLE) < 1) {
                shouldQuit = true;
                break;
            }
        } else {
            std::this_thread::sleep_for(std::chrono::milliseconds(16));
        }

        // 3. Text input (non-blocking drain from input thread queue)
        std::string line;
        bool handledAnyLine = false;
        while (console.tryPop(line)) {
            handleTextLine(line, mind, mindFilePath, shouldQuit);
            handledAnyLine = true;
            if (shouldQuit) {
                break;
            }
        }

        if (!shouldQuit && console.isEof()) {
            std::cout << "\nEnd of input reached. Shutting down...\n";
            shouldQuit = true;
            break;
        }

        if (handledAnyLine && !shouldQuit) {
            std::cout << "> " << std::flush;
        }
    }

    console.stop();
    if (useCamera) {
        camera.release();
        cv::destroyAllWindows();
    }

    saveAndReport(mind, mindFilePath);
    std::cout << "Exited cleanly.\n";
    return 0;
}
