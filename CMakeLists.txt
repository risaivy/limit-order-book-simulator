cmake_minimum_required(VERSION 3.15)

project(lob_sim LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_executable(lob_sim src/main.cpp src/matching_engine.cpp src/order_book.cpp)
target_include_directories(lob_sim PRIVATE include)