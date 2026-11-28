# unifierRam Architecture

## Overview

`unifierRam` is structured around a separation between unprivileged presentation, deterministic native telemetry/policy evaluation, and optional workload-integrated Direct3D 12 resource experimentation.

## Process Boundaries

1. **Probe CLI (`src/unifierRam_probe.exe`)**
   - Standalone initial milestone diagnostic.
   - Enumerates all DXGI adapters and reports physical RAM (`GlobalMemoryStatusEx`) and DXGI video memory capacities/budgets (`IDXGIAdapter3::QueryVideoMemoryInfo`).
   - Makes no system modifications and allocates no GPU resources.

2. **Native Core (`core/`)**
   - `core/hardware`: DXGI adapter enumeration and D3D12 architecture feature queries (`D3D12_FEATURE_DATA_ARCHITECTURE1` / `D3D12_FEATURE_DATA_ARCHITECTURE`).
   - `core/monitoring`: Structured telemetry snapshots, bounded ring-buffer retention (`BoundedTelemetryPipeline`), and non-busy-waiting background collector (`TelemetryCollector`).
   - `core/memory`: Deterministic pressure detector (`PressureDetector`) with hysteresis/dwell times and advisory policy engine (`PolicyEngine`).
   - `core/safety`: Input/interval validation, RAII COM utilities, allocation ceilings, and no-op fallback guarantees.
   - `core/graphics` *(planned)*: D3D12 resource heap experiments, fences, and lifetime tracking.
   - `core/optimization` *(planned)*: Workload profiles (`Balanced`, `Gaming`, `Productivity`, `AI`) and benchmark lab.

3. **Desktop UI (`apps/desktop/`, planned)**
   - Unprivileged WinUI 3 application consuming read-only telemetry and policy recommendations.

4. **Optional Service Host (`apps/service/`, planned)**
   - Introduced only if privileged or cross-session background collection is shown to be necessary.
   - Communicates over ACL-restricted named pipes with authenticated caller validation, message-size caps, and strict command allowlists.

5. **Integration SDK (`sdk/`, planned)**
   - Opt-in API for compatible applications to query advisory memory pressure and manage their own resources.
