# SPDX-License-Identifier: MIT
# FitBerry (BB10 client for a self-hosted SparkyFitness server).
# Built in CI with ghcr.io/xiazy/blackberry10-toolchain (bb10-build, BB10_CONFIGURATION=Device-CMake).
cmake_minimum_required(VERSION 3.20)
project(fitberry LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 11)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/arm/o.le-v7-g")
include(BB10Qt4)
qt4_wrap_cpp(MOC_SOURCES src/SparkyClient.h)
add_executable(fitberry src/main.cpp src/SparkyClient.cpp src/DiaryParse.cpp ${MOC_SOURCES})
target_include_directories(fitberry PRIVATE src)
target_link_libraries(fitberry PRIVATE
    bbcascades bbsystem bbdata bb QtDeclarative QtScript QtSvg QtSql QtXmlPatterns QtGui QtNetwork socket QtCore)
