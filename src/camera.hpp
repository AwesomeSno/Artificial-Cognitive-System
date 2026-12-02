#pragma once

#include <opencv2/core.hpp>
#include <opencv2/videoio.hpp>

class Camera {
public:
    Camera() = default;
    ~Camera();

    Camera(const Camera&) = delete;
    Camera& operator=(const Camera&) = delete;

    // Opens the specified camera device. Prints a clear error to stderr on failure.
    bool open(int deviceIndex = 0);

    // Grabs the next frame into `frame`. Returns false if the frame could not be read.
    bool grab(cv::Mat& frame);

    // Releases the camera device if open.
    void release();

    bool isOpen() const;

private:
    cv::VideoCapture cap_;
    int deviceIndex_ = 0;
};
