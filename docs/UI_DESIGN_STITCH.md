# UI Design System (StitchMCP)

The `unifierRam` desktop interface follows the **"Fluent Precision Telemetry"** design system generated via StitchMCP (`projects/18284005197940900981`, screen `a61a1850ae014504aae561855c9ed3c7`), modeled on the Windows 11 Task Manager **Performance** split-pane architecture.

## Color Tokens

| Token | Hex | Usage |
|---|---|---|
| Base Canvas | `#0F1218` | Main analytical workspace |
| Lowest Surface | `#0B0E14` | Top chrome, chart plotwells, footer |
| Navigation Rail | `#131720` | Fixed `276px` Task Manager left rail |
| Card Surface | `#161B24` | Telemetry cards, stats grids, sparkline tiles |
| Elevated Surface | `#1D2330` | Active selection tiles, segmented controls |
| Structural Border | `#262F3F` | `1px` crisp containment & dotted graph grid |
| Primary Cyan | `#38BDF8` | System RAM series & active accents |
| Secondary Violet | `#CEBDFF` | Discrete GPU VRAM & commit overlays |
| Tertiary Emerald | `#4EE6AA` | Integrated UMA, WDDM shared pool, healthy state |
| Warning / Critical | `#FBBF24` / `#F87171` | Pressure alerts & host low-RAM/commit guards |

## Combined Memory (RAM + VRAM) Representation

In keeping with `README.md`, `unifierRam` never claims to create physical VRAM or double-count shared system memory:
- **Combined Physical Hardware Memory** = `Host System Physical RAM` + `Distinct Dedicated VRAM` across hardware GPUs.
- **WDDM Shared GPU Pool** is displayed distinctly as **host-RAM backed**, alongside per-adapter D3D12 architecture (`UMA`, `CacheCoherentUMA`) and current-process DXGI `Local` / `Non-Local` budgets.
