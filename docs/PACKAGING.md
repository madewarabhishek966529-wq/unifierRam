# Build, Install & Release Packaging

## Native C++20 Build & Verification

From an **x64 Native Tools Command Prompt for VS 2022**:

```powershell
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build --output-on-failure --verbose
```

## Local Staging Install & CPack Archive

```powershell
cmake --install build --prefix out\install
cpack --config build\CPackConfig.cmake -B out\packages
```

The staged prefix and ZIP archive include:
- `bin\unifierRam_ui.exe` — Native Windows 11 Direct2D desktop dashboard (`Overview`, `D3D12 Benchmark Lab`, `Policy, Safety & IPC`)
- `bin\unifierRam_probe.exe` — Milestone 1 standalone hardware/memory inventory probe
- `bin\unifierRam_cli.exe` — Telemetry, advisory policy, D3D12 experiment, and IPC client CLI
- `bin\unifierRam_service_host.exe` — Unprivileged ACL-hardened named-pipe telemetry host
- `bin\unifierRam_sdk.dll` — C ABI shared library for opt-in apps and C# P/Invoke integration
- `include\unifierram_sdk.h`, `include\unifierram_sdk.hpp` — SDK headers
- `lib\unifierRam_sdk.lib` (import library) & `share\doc\unifierRam\` documentation

## Optional Upstream GoogleTest

To build `unifierRam_tests` against upstream GoogleTest instead of the bundled offline harness:
- Ensure GoogleTest is discoverable via vcpkg/CMake (`find_package(GTest CONFIG)`), or configure with `-DUNIFIERRAM_FETCH_GTEST=ON` when online.

## WinUI 3 Desktop UI Prerequisites (Milestone 7)

`apps/desktop/` targets C# / WinUI 3 on the Windows App SDK stable channel. Before building the desktop UI, install:
1. **.NET 8 SDK** (`dotnet --list-sdks` must show an installed SDK)
2. **Windows App SDK** workload / NuGet restore access

Once installed, the WinUI 3 app can bind directly to `unifierRam_sdk.dll` via P/Invoke or connect to `\\.\pipe\unifierRam_telemetry_v1` served by `unifierRam_service_host.exe`.
