#pragma once

#include <atomic>
#include <mutex>
#include <queue>
#include <string>
#include <thread>

class ConsoleInput {
public:
    ConsoleInput() = default;
    ~ConsoleInput();

    ConsoleInput(const ConsoleInput&) = delete;
    ConsoleInput& operator=(const ConsoleInput&) = delete;

    // Starts the background thread that reads lines from stdin.
    void start();

    // Signals the background thread to stop and joins it cleanly.
    void stop();

    // Pops the next available line from the thread-safe queue.
    // Returns true if a line was popped, false if the queue is empty.
    bool tryPop(std::string& outLine);

    // Returns true if stdin reached EOF.
    bool isEof() const;

private:
    void readLoop();

    std::thread worker_;
    std::mutex queueMutex_;
    std::queue<std::string> queue_;
    std::atomic<bool> running_{false};
    std::atomic<bool> eof_{false};
};
