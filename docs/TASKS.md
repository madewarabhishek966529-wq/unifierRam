# Active Task Tracker

## Milestone 1: Hardware & Memory Inventory Probe
- [x] Configure CMake + Ninja / MSVC x64 C++20 build (`CMakeLists.txt`)
- [x] Implement `unifierRam_probe.exe` in `src/main.cpp`
- [x] Enumerate all DXGI adapters and query `IDXGIAdapter3` local/non-local memory info
- [x] Report physical/commit RAM via `GlobalMemoryStatusEx`
- [x] Explicitly report unsupported queries instead of treating them as zero

## Milestone 2–5: Native Core Foundation & Deterministic Tests
- [x] Structured telemetry data structures (`core/monitoring/telemetry_types.hpp`)
- [x] D3D12 architecture detection (`core/hardware/adapter_discovery.*`)
- [x] Bounded telemetry ring buffer & background collector (`core/monitoring/`)
- [x] Pressure detector with hysteresis/dwell rules & advisory policy engine (`core/memory/`)
- [x] Safety limits, interval validation, and RAII helpers (`core/safety/`)
- [x] Deterministic unit tests & local hardware smoke tests (`tests/`)

## Milestone 6, 8 & 9: D3D12 Experiments, Profiles/Benchmark Lab & Integration SDK
- [x] Safety controller with allocation ceilings, timeouts, and rollback (`core/safety/safety_controller.*`)
- [x] D3D12 committed baseline vs placed-heap reuse experiments (`core/graphics/d3d12_experiment.*`)
- [x] Workload profiles (`Balanced`, `Gaming`, `Productivity`, `AI`) & statistical `BenchmarkLab` (`core/optimization/`)
- [x] Bounded SQLite settings & benchmark history store using `winsqlite3` (`core/optimization/telemetry_store.*`)
- [x] Opt-in C ABI & C++20 integration SDK (`sdk/`)
- [x] Native CLI (`apps/cli/main.cpp` -> `unifierRam_cli.exe`)
- [x] Safety, optimization, SQLite, D3D12 experiment, and SDK tests (`tests/`)

## Upcoming Milestones
- [ ] Milestone 7: WinUI 3 desktop dashboard (`apps/desktop/`, requires .NET 8 SDK + Windows App SDK)
- [ ] Milestone 10–11: Service host (if justified), soak tests, WPR/GPUView validation, installer packaging
