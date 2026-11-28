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

## Upcoming Milestones
- [ ] Milestone 6: D3D12 resource experiment harness (`core/graphics/`)
- [ ] Milestone 7: WinUI 3 desktop dashboard (`apps/desktop/`)
- [ ] Milestone 8: Workload profiles & SQLite benchmark history (`core/optimization/`)
- [ ] Milestone 9: Opt-in application integration SDK (`sdk/`)
- [ ] Milestone 10–11: Service host (if justified), soak tests, WPR/GPUView validation, packaging
