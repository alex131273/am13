cmake_minimum_required(VERSION 3.16)
project(intraday_quant VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# Compiler warnings
add_compile_options(-Wall -Wextra -Wpedantic -O2)

# Library
add_library(intraday_lib
    src/market_data.cpp
    src/signal_generator.cpp
    src/order_manager.cpp
    src/risk_manager.cpp
    src/strategy_engine.cpp
    src/backtester.cpp
)
target_include_directories(intraday_lib PUBLIC include)

# Main executable
add_executable(intraday_strategy src/main.cpp)
target_link_libraries(intraday_strategy PRIVATE intraday_lib)

# Tests
enable_testing()
add_executable(test_strategy tests/test_strategy.cpp)
target_link_libraries(test_strategy PRIVATE intraday_lib)
add_test(NAME StrategyTests COMMAND test_strategy)
