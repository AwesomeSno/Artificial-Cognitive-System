cmake_minimum_required(VERSION 3.16)
project(ns_ai VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Help CMake find Homebrew OpenCV on macOS if not on default prefix
if(APPLE AND EXISTS "/opt/homebrew/opt/opencv")
    list(APPEND CMAKE_PREFIX_PATH "/opt/homebrew/opt/opencv")
endif()

find_package(OpenCV REQUIRED)

add_executable(ns_ai
    src/main.cpp
    src/camera.cpp
    src/console_input.cpp
    src/mind.cpp
    src/mind_storage.cpp
)

target_include_directories(ns_ai PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
    ${OpenCV_INCLUDE_DIRS}
)

target_link_libraries(ns_ai PRIVATE ${OpenCV_LIBS})

if(MSVC)
    target_compile_options(ns_ai PRIVATE /W4)
else()
    target_compile_options(ns_ai PRIVATE -Wall -Wextra -Wpedantic)
endif()
