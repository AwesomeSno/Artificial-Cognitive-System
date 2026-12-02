#include "camera.hpp"
#include "console_input.hpp"
#include "mind.hpp"

#include <chrono>
#include <iomanip>
#include <iostream>
#include <opencv2/highgui.hpp>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

namespace {

constexpr const char* kWindowName = "NS_AI - Body & Mind (Phase 2)";
constexpr int kMaxStartupEmptyFrames = 30;
constexpr int kMaxStreamFailures = 10;

void printHelp() {
    std::cout << "Available commands:\n"
              << "  /help               - Show this list of commands\n"
              << "  /link <w1> <w2>     - Link two concepts (creates them if needed)\n"
              << "  /activate <word>    - Spread activation from a concept\n"
              << "  /tick [n]           - Advance time by n ticks (default 1)\n"
              << "  /mind               - Print current concepts, labels, and links\n"
              << "  /quit               - Exit the program cleanly\n";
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

void handleCommand(const std::string& line, Mind& mind, bool& shouldQuit) {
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
        std::cout << "[Mind] Advanced time by " << res.ticksAdvanced
                  << " ticks (now tick " << res.currentTick << "). Forgot "
                  << res.forgottenLinks.size() << " links.\n";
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

void handleTextLine(const std::string& line, Mind& mind, bool& shouldQuit) {
    if (line.empty()) {
        return;
    }

    if (line[0] == '/') {
        handleCommand(line, mind, shouldQuit);
        return;
    }

    if (Mind::tokenize(line).empty()) {
        return;
    }

    // [TEXT INPUT] Phase 2 (Step 6): 1 tick + decay, tokenize/observe, and co-occurrence learning.
    const LearnResult res = mind.learnFromLine(line);
    for (const ForgottenLink& f : res.forgottenLinks) {
        std::cout << "[Mind] Forgot link: " << f.word1 << " <-> " << f.word2 << "\n";
    }
    for (const ObserveResult& obs : res.observed) {
        std::cout << "[Mind] " << (obs.created ? "Created" : "Found")
                  << " concept #" << obs.conceptId << " for \"" << obs.normalizedWord << "\""
                  << " (total concepts: " << mind.conceptCount() << ")\n";
    }
    std::cout << "[Mind] Learned: " << res.newLinks << " new links, "
              << res.strengthenedLinks << " strengthened.\n";
}

} // namespace

int main(int argc, char* argv[]) {
    int cameraIndex = 0;
    bool useCamera = true;

    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--no-camera") {
            useCamera = false;
        } else {
            try {
                cameraIndex = std::stoi(arg);
            } catch (const std::exception&) {
                std::cerr << "[Error] Invalid argument '" << arg
                          << "'. Expected a camera index (e.g. 0) or --no-camera.\n";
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

    ConsoleInput console;
    console.start();

    std::cout << "NS_AI Phase 2 - Step 6 (Learning and Forgetting) started.\n"
              << "Type text to learn, /link, /activate, /tick [n], /mind, or /quit.\n"
              << "> " << std::flush;

    bool shouldQuit = false;
    bool hasReceivedFrame = false;
    int consecutiveFailures = 0;

    while (!shouldQuit) {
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
            handleTextLine(line, mind, shouldQuit);
            handledAnyLine = true;
            if (shouldQuit) {
                break;
            }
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

    std::cout << "Exited cleanly.\n";
    return 0;
}
