# Security & Reliability Principles

`unifierRam` enforces conservative safety invariants across every layer:

- **No Kernel or Driver Modifications:** No custom display/kernel drivers, undocumented kernel APIs, or page-table manipulation.
- **No Global System Overrides:** Never automatically modifies BIOS settings, GPU drivers, page files, registry keys, or WDDM limits.
- **No Arbitrary Process Interference:** Never hijacks third-party allocations or terminates user applications.
- **Least Privilege:** The WinUI 3 desktop app runs without elevation. A Windows service is deferred until a concrete need is proven and will use minimal privileges.
- **IPC Hardening (Service Milestone):** Named pipes must apply explicit restrictive ACLs, validate caller identity, enforce protocol versioning, bound message sizes, and validate every adapter index, size, and command against an allowlist.
- **Native Safety:**
  - RAII (`Microsoft::WRL::ComPtr` and standard smart pointers) for all COM interfaces and native handles.
  - Bounded ring buffers for telemetry retention and bounded SQLite history storage.
  - Validated sampling intervals (no busy-wait polling loops).
  - Safe no-op fallbacks and reversible actions whenever hardware queries fail or safety ceilings are reached.
