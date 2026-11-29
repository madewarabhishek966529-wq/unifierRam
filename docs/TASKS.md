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
- [x] Bounded telemetry ring buffer, DXGI budget-change notifications, & background collector (`core/monitoring/`)
- [x] Pressure detector (RAM + commit pressure, hysteresis/dwell) & advisory policy engine (`core/memory/`)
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

## Milestone 10: Security, IPC, Soak & Overhead Validation
- [x] Versioned, bounded local named-pipe protocol with strict command allowlist (`apps/service/ipc_protocol.*`)
- [x] Restrictive SDDL (`D:P` current user SID + `SYSTEM`), `PIPE_REJECT_REMOTE_CLIENTS`, and caller SID impersonation check (`apps/service/named_pipe_ipc.*`)
- [x] Unprivileged service host daemon (`apps/service/service_host.*`, `apps/service/main.cpp` -> `unifierRam_service_host.exe`)
- [x] IPC security, protocol fuzz/validation, 2000-cycle soak test, and live idle CPU/RAM overhead measurement (`tests/test_ipc_and_soak.cpp`, `unifierRam_cli.exe --benchmark-overhead`)

## Milestone 7: Desktop Dashboards (`unifierRam_ui.exe` + WinUI 3)
- [x] Build & verify native Windows 11 Direct2D + DirectWrite dashboard (`apps/ui/` -> `unifierRam_ui.exe`) displaying live telemetry, D3D12 architecture, Benchmark Lab, SQLite history, pressure policy, safety ceilings, and Service IPC status
- [x] Implement WinUI 3 XAML/C# dashboard source (`apps/desktop/`: P/Invoke `NativeSdkInterop`, `ServicePipeClient`, `DashboardViewModel`, `MainWindow.xaml`, `Package.appxmanifest`)
- [ ] Build & launch verification of `apps/desktop/UnifierRam.Desktop.csproj` (pending `.NET 8 SDK` + `Windows App SDK` installation)

## Milestone 11: Native Packaging, Shared SDK & Benchmarking Docs
- [x] Export `unifierRam_sdk.dll` C ABI for opt-in apps and future WinUI 3 P/Invoke (`sdk/`, `CMakeLists.txt`)
- [x] Add service client commands (`--service-ping`, `--service-snapshot`, `--service-set-profile`) to `unifierRam_cli.exe`
- [x] Add `cmake --install` layout, `CPack` ZIP release package configuration, & automation scripts (`CMakeLists.txt`, `scripts/`)
- [x] Document reproducible benchmarking & packaging workflows (`docs/BENCHMARKING.md`, `docs/PACKAGING.md`)
