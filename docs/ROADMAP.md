# Development Roadmap

Follows the development sequence defined in `README.md`:

1. **Hardware/Memory Probe (`src/`)** — Standalone console probe (`unifierRam_probe.exe`) enumerating DXGI adapters, budgets, and physical RAM.
2. **Structured Telemetry Model & Unit Tests (`core/monitoring/`, `tests/`)** — Normalized system and per-adapter snapshots with validity metadata.
3. **D3D12 Architecture Capability Detection (`core/hardware/`)** — `D3D12_FEATURE_DATA_ARCHITECTURE1` / `D3D12_FEATURE_DATA_ARCHITECTURE` queries (`UMA`, `CacheCoherentUMA`, `TileBasedRenderer`, `IsolatedMMU`).
4. **Background Telemetry Collector & Bounded Pipeline (`core/monitoring/`)** — Non-busy-waiting periodic sampler and fixed-capacity ring buffer.
5. **Pressure Detector & Policy Engine (`core/memory/`)** — Deterministic hysteresis/dwell detector and explainable advisory recommendations.
6. **D3D12 Resource Experiment Application (`core/graphics/`)** — Controlled heap/resource placement and reuse experiments with fences and benchmarks.
7. **WinUI 3 Dashboard (`apps/desktop/`)** — Read-only live telemetry dashboard in C# / Windows App SDK.
8. **Profiles & Explainable Recommendations (`core/optimization/`)** — Balanced, Gaming, Productivity, and AI workload profiles with SQLite persistence.
9. **Integration SDK (`sdk/`)** — Opt-in API for compatible applications.
10. **Validation & Hardening (`tests/`, `apps/service/`)** — Security review, compatibility testing, soak tests, and WPR/GPUView benchmark validation.
11. **Installer & Release Packaging** — Signed reproducible distribution package.
