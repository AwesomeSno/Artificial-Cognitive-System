#include "camera.hpp"

#include <iostream>

Camera::~Camera() {
    release();
}

bool Camera::open(int deviceIndex) {
    release();
    deviceIndex_ = deviceIndex;

    if (!cap_.open(deviceIndex_)) {
        std::cerr << "[Camera Error] Could not open camera device " << deviceIndex_
                  << ". Please check that a webcam is connected and camera permissions are granted.\n";
        return false;
    }

    return true;
}

bool Camera::grab(cv::Mat& frame) {
    if (!cap_.isOpened()) {
        return false;
    }

    if (!cap_.read(frame) || frame.empty()) {
        return false;
    }

    return true;
}

void Camera::release() {
    if (cap_.isOpened()) {
        cap_.release();
    }
}

bool Camera::isOpen() const {
    return cap_.isOpened();
}
