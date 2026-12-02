#include "camera.hpp"
#include "console_input.hpp"

#include <iostream>
#include <opencv2/highgui.hpp>
#include <string>

namespace {

constexpr const char* kWindowName = "NS_AI - Body (Phase 1)";
constexpr int kMaxStartupEmptyFrames = 30;
constexpr int kMaxStreamFailures = 10;

void printHelp() {
    std::cout << "Available commands:\n"
              << "  /help  - Show this list of commands\n"
              << "  /quit  - Exit the program cleanly\n";
}

void handleTextLine(const std::string& line, bool& shouldQuit) {
    if (line.empty()) {
        return;
    }

    if (line[0] == '/') {
        if (line == "/quit") {
            std::cout << "Shutting down...\n";
            shouldQuit = true;
        } else if (line == "/help") {
            printHelp();
        } else {
            std::cout << "Unknown command: " << line << " (type /help for commands)\n";
        }
        return;
    }

    // [TEXT INPUT] Phase 2+: forward user text to the mind/reasoning module.
    std::cout << "You said: " << line << "\n";
}

} // namespace

int main(int argc, char* argv[]) {
    int cameraIndex = 0;
    if (argc > 1) {
        try {
            cameraIndex = std::stoi(argv[1]);
        } catch (const std::exception&) {
            std::cerr << "[Error] Invalid camera index '" << argv[1]
                      << "'. Expected an integer (e.g. 0).\n";
            return 1;
        }
    }

    Camera camera;
    if (!camera.open(cameraIndex)) {
        return 1;
    }

    cv::namedWindow(kWindowName, cv::WINDOW_AUTOSIZE);

    ConsoleInput console;
    console.start();

    std::cout << "NS_AI Phase 1 (Body) started.\n"
              << "Type messages below or press 'q' in the camera window to quit.\n"
              << "Type /help for available commands.\n"
              << "> " << std::flush;

    bool shouldQuit = false;
    bool hasReceivedFrame = false;
    int consecutiveFailures = 0;

    while (!shouldQuit) {
        // 1. Vision input
        cv::Mat frame;
        if (camera.grab(frame)) {
            hasReceivedFrame = true;
            consecutiveFailures = 0;

            // [VISION INPUT] Phase 2+: forward frame to the perception/vision module.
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

        // 2. Window & keyboard events (keeps GUI responsive without blocking)
        const int key = cv::waitKey(1);
        if (key == 'q' || key == 'Q') {
            shouldQuit = true;
            break;
        }
        if (cv::getWindowProperty(kWindowName, cv::WND_PROP_VISIBLE) < 1) {
            shouldQuit = true;
            break;
        }

        // 3. Text input (non-blocking drain from input thread queue)
        std::string line;
        bool handledAnyLine = false;
        while (console.tryPop(line)) {
            handleTextLine(line, shouldQuit);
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
    camera.release();
    cv::destroyAllWindows();

    std::cout << "Exited cleanly.\n";
    return 0;
}
