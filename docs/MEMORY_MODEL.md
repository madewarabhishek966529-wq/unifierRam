# Memory Model & Pressure Policy

## Hardware Topology Principles

- `unifierRam` never creates physical VRAM, never converts system RAM into dedicated VRAM, and never overrides WDDM residency/scheduling.
- Adapter architecture must be determined by querying `D3D12_FEATURE_DATA_ARCHITECTURE1` (or `D3D12_FEATURE_DATA_ARCHITECTURE` when `ARCHITECTURE1` is unsupported) to inspect `UMA` and `CacheCoherentUMA`.
- UMA status is **never** inferred solely from vendor ID, adapter description string, marketing labels, or `SharedSystemMemory`.
- Multi-adapter and hybrid GPU systems enumerate every adapter independently and preserve the distinction between `DXGI_MEMORY_SEGMENT_GROUP_LOCAL` and `DXGI_MEMORY_SEGMENT_GROUP_NON_LOCAL`.
- Unsupported `IDXGIAdapter3` or failing `QueryVideoMemoryInfo` calls are reported explicitly as unsupported/invalid rather than treated as `0` bytes.

## Advisory Pressure Policy

The deterministic pressure detector applies hysteresis and minimum dwell windows to prevent oscillation on transient spikes:

| Transition | Condition | Minimum Dwell |
|---|---|---|
| Enter `Warning` | `CurrentUsage / Budget >= 0.80` | 5 seconds |
| Enter `Critical` | `CurrentUsage / Budget >= 0.90` | 3 seconds |
| Clear `Critical` | `CurrentUsage / Budget < 0.82` | 10 seconds |
| Clear `Warning` | `CurrentUsage / Budget < 0.72` | 10 seconds |

### Additional Guards

1. **Telemetry Validity & Freshness:** Stale snapshots (default max age 5s) or invalid/unsupported budget queries cannot trigger or hold `Warning`/`Critical` escalation.
2. **System RAM Guard:** When available physical RAM is critically low, the policy engine prohibits recommending increases in shared-memory/upload allocations.
3. **Reuse First:** Advisory recommendations prioritize reusing or releasing unneeded application-owned resources before considering cross-segment placement.
4. **Explainability:** Every recommendation carries a human-readable explanation citing the measured usage ratio, budget state, and system RAM status.
