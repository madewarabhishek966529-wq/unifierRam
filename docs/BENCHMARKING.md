# Validation & Benchmarking Guide

## Reproducible Benchmark Methodology

Every performance claim in `unifierRam` must compare a reproducible baseline against an optimized strategy under identical conditions:

1. **Workload parity:** Same iteration count, buffer sizes, working-set count, and GPU copy workload.
2. **Environment parity:** Same Windows power mode, GPU driver version, display configuration, and thermal state.
3. **Full distribution reporting:** Track average latency, min/max, `p50`, `p95`, `p99` (1% slow), `p99.9` (0.1% slow), estimated FPS equivalents, and DXGI `LOCAL`/`NON_LOCAL` peak process usage.
4. **Honest verdicts:** Neutral or negative deltas are reported verbatim and flagged via `regressionDetected`.

## Running Built-In Experiments

```powershell
# Integrated GPU (e.g. Adapter 0)
.\build\unifierRam_cli.exe --experiment --adapter 0 --iterations 30 --size-kb 1024 --buffers 4 --profile Balanced --db benchmarks.db

# Discrete GPU (e.g. Adapter 1)
.\build\unifierRam_cli.exe --experiment --adapter 1 --iterations 30 --size-kb 1024 --buffers 4 --profile Balanced --db benchmarks.db

# Review stored benchmark history
.\build\unifierRam_cli.exe --history --db benchmarks.db

# Measure idle monitoring CPU & working-set overhead
.\build\unifierRam_cli.exe --benchmark-overhead --duration 5 --interval-ms 1000
```

## Deeper Profiling with WPR & GPUView

For kernel/driver residency, paging, and command-queue timeline verification:

1. Start capture using Windows Performance Recorder (`wpr -start GPU -filemode` or `GPUView` capture scripts).
2. Execute `unifierRam_cli.exe --experiment ...` for baseline and placed-heap reuse runs.
3. Stop capture (`wpr -stop unifierRam_trace.etl`) and inspect WDDM allocation paging, fence waits, and GPU engine utilization in Windows Performance Analyzer / GPUView.
