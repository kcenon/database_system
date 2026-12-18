// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
// Copyright (c) 2021-2025, 🍀☀🌕🌥 🌊
// See the LICENSE file in the project root for full license information.

/**
 * @file main_bench.cpp
 * @brief Main entry point for database_system benchmarks
 * Phase 0, Task 0.2
 */

#include <benchmark/benchmark.h>
#include <iostream>

int main(int argc, char** argv) {
    std::cout << "========================================\n";
    std::cout << "database_system Performance Benchmarks\n";
    std::cout << "Phase 0: Baseline Measurement\n";
    std::cout << "========================================\n\n";

    benchmark::Initialize(&argc, argv);
    if (benchmark::ReportUnrecognizedArguments(argc, argv)) return 1;

    benchmark::RunSpecifiedBenchmarks();
    benchmark::Shutdown();

    std::cout << "\nBenchmarks Complete\n";
    return 0;
}
