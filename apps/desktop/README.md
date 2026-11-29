# apps/desktop (WinUI 3 Dashboard)

Unprivileged C# / WinUI 3 (Windows App SDK stable channel) desktop dashboard displaying read-only system RAM, per-adapter D3D12 architecture (`UMA`, `CacheCoherentUMA`), local/non-local DXGI budgets, pressure states, and explainable policy recommendations.

## Data Sources

1. **Primary (when running):** Connects to `unifierRam_service_host.exe` over the ACL-hardened local named pipe (`\\.\pipe\unifierRam_telemetry_v1`).
2. **Fallback:** Calls `unifierRam_sdk.dll` directly via P/Invoke (`Interop/NativeSdkInterop.cs`) without requiring elevation.

## Prerequisites & Build

Requires **.NET 8 SDK** and **Windows App SDK** package restore access:

```powershell
# Build native SDK DLL first
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --target unifierRam_sdk_shared

# Build WinUI 3 desktop UI
dotnet build apps/desktop/UnifierRam.Desktop.csproj -c Release -p:Platform=x64
```
