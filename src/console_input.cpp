#include "console_input.hpp"

#include <cerrno>
#include <iostream>
#include <poll.h>
#include <unistd.h>

ConsoleInput::~ConsoleInput() {
    stop();
}

void ConsoleInput::start() {
    if (running_.exchange(true)) {
        return;
    }
    eof_.store(false);
    worker_ = std::thread(&ConsoleInput::readLoop, this);
}

void ConsoleInput::stop() {
    if (!running_.exchange(false)) {
        return;
    }
    if (worker_.joinable()) {
        worker_.join();
    }
}

bool ConsoleInput::tryPop(std::string& outLine) {
    std::lock_guard<std::mutex> lock(queueMutex_);
    if (queue_.empty()) {
        return false;
    }
    outLine = std::move(queue_.front());
    queue_.pop();
    return true;
}

bool ConsoleInput::isEof() const {
    return eof_.load();
}

void ConsoleInput::readLoop() {
    while (running_.load()) {
        // Check if std::cin already has buffered characters before polling.
        if (std::cin.rdbuf()->in_avail() == 0) {
            struct pollfd pfd{};
            pfd.fd = STDIN_FILENO;
            pfd.events = POLLIN;

            const int ret = ::poll(&pfd, 1, 50);
            if (ret < 0) {
                if (errno == EINTR) {
                    continue;
                }
                break;
            }
            if (ret == 0) {
                continue; // Timeout: re-check running_ flag
            }
            if ((pfd.revents & (POLLERR | POLLNVAL)) != 0) {
                break;
            }
        }

        std::string line;
        if (!std::getline(std::cin, line)) {
            eof_.store(true);
            break;
        }

        {
            std::lock_guard<std::mutex> lock(queueMutex_);
            queue_.push(std::move(line));
        }
    }

    running_.store(false);
}
