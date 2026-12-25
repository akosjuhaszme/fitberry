cmake_minimum_required(VERSION 3.20)
project(FitBerryHostTests LANGUAGES CXX)

enable_testing()

add_executable(httpparse_tests httpparse_tests.cpp ../app/src/HttpParse.cpp)
target_compile_features(httpparse_tests PRIVATE cxx_std_11)
target_include_directories(httpparse_tests PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party/doctest"
    "${CMAKE_CURRENT_SOURCE_DIR}/../app/src"
)
add_test(NAME httpparse_tests COMMAND httpparse_tests)
