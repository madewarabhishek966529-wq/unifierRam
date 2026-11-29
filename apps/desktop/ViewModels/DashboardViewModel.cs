using System;
using System.Collections.ObjectModel;
using System.ComponentModel;
using System.Runtime.CompilerServices;
using System.Threading;
using System.Threading.Tasks;
using UnifierRam.Desktop.Interop;
using UnifierRam.Desktop.Models;
using UnifierRam.Desktop.Services;

namespace UnifierRam.Desktop.ViewModels;

public sealed class DashboardViewModel : INotifyPropertyChanged, IDisposable
{
    private readonly ServicePipeClient _pipeClient = new();
    private SafeUnifierRamContextHandle? _nativeCtx;
    private string _activeProfile = "Balanced";
    private string _dataSourceLabel = "Initializing...";
    private string _combinedMemoryHeadline = "Waiting for unified memory telemetry...";
    private string _systemRamSummary = "Waiting for telemetry...";
    private string _vramSummary = "Waiting for GPU VRAM...";
    private string _sharedPoolSummary = "Waiting for WDDM shared pool...";
    private string _statusMessage = "Read-only monitoring ready.";

    public event PropertyChangedEventHandler? PropertyChanged;

    public ObservableCollection<AdapterCardItem> Adapters { get; } = new();

    public string ActiveProfile
    {
        get => _activeProfile;
        private set => SetField(ref _activeProfile, value);
    }

    public string DataSourceLabel
    {
        get => _dataSourceLabel;
        private set => SetField(ref _dataSourceLabel, value);
    }

    public string CombinedMemoryHeadline
    {
        get => _combinedMemoryHeadline;
        private set => SetField(ref _combinedMemoryHeadline, value);
    }

    public string SystemRamSummary
    {
        get => _systemRamSummary;
        private set => SetField(ref _systemRamSummary, value);
    }

    public string VramSummary
    {
        get => _vramSummary;
        private set => SetField(ref _vramSummary, value);
    }

    public string SharedPoolSummary
    {
        get => _sharedPoolSummary;
        private set => SetField(ref _sharedPoolSummary, value);
    }

    public string StatusMessage
    {
        get => _statusMessage;
        private set => SetField(ref _statusMessage, value);
    }

    public async Task SetProfileAsync(string profileName, CancellationToken ct)
    {
        ActiveProfile = profileName;
        _nativeCtx?.Dispose();
        _nativeCtx = null;

        var (ok, status, _, error) = await _pipeClient.TrySetProfileAsync(profileName, ct);
        StatusMessage = (!ok || status != 0)
            ? $"Switched local profile to {profileName} (service unavailable: {error})"
            : $"Active profile set to {profileName}.";

        await RefreshAsync(ct);
    }

    public async Task RefreshAsync(CancellationToken ct)
    {
        // Always collect dedicated/shared adapter metadata via Direct Native SDK so Unified RAM+VRAM stays exact.
        RefreshViaDirectNativeSdk();

        var (pipeOk, snapshot, _) = await _pipeClient.TryGetSnapshotAsync(ct);
        if (pipeOk && snapshot is not null)
        {
            DataSourceLabel = $"Service IPC (Seq #{snapshot.SequenceId})";
            ActiveProfile = snapshot.Profile;
            ulong inUse = snapshot.TotalPhysicalBytes > snapshot.AvailablePhysicalBytes
                ? snapshot.TotalPhysicalBytes - snapshot.AvailablePhysicalBytes
                : 0;
            SystemRamSummary =
                $"In use: {FormatBytes(inUse)} / {FormatBytes(snapshot.TotalPhysicalBytes)} ({snapshot.MemoryLoadPercent}%) · Avail: {FormatBytes(snapshot.AvailablePhysicalBytes)}";
            StatusMessage = "Live Task Manager telemetry updated via ACL service host.";
        }
    }

    private void RefreshViaDirectNativeSdk()
    {
        try
        {
            if (_nativeCtx is null || _nativeCtx.IsInvalid)
            {
                var status = NativeSdkInterop.CreateContext(
                    NativeSdkInterop.ApiVersion, ActiveProfile, out var handle);
                if (status != UnifierRamStatus.Ok || handle.IsInvalid)
                {
                    DataSourceLabel = "Native SDK Error";
                    StatusMessage = $"Failed to initialize unifierRam_sdk.dll ({status}).";
                    return;
                }
                _nativeCtx = handle;
            }

            if (NativeSdkInterop.GetAdapterCount(_nativeCtx, out uint count) != UnifierRamStatus.Ok)
            {
                DataSourceLabel = "Native SDK Error";
                StatusMessage = "Adapter enumeration failed safely.";
                return;
            }

            DataSourceLabel = "Direct Native SDK (unifierRam_sdk.dll)";
            Adapters.Clear();

            ulong totalSysRam = 0;
            ulong availSysRam = 0;
            ulong distinctVram = 0;
            ulong sharedPool = 0;

            for (uint i = 0; i < count; i++)
            {
                if (NativeSdkInterop.GetAdapterInfo(_nativeCtx, i, out var info) != UnifierRamStatus.Ok ||
                    NativeSdkInterop.EvaluateAdvisory(_nativeCtx, i, out var adv) != UnifierRamStatus.Ok)
                {
                    continue;
                }

                if (i == 0)
                {
                    totalSysRam = adv.SystemTotalPhysicalBytes;
                    availSysRam = adv.SystemAvailablePhysicalBytes;
                }
                if (info.IsSoftware == 0)
                {
                    distinctVram += info.DedicatedVideoBytes;
                    if (info.SharedSystemBytes > sharedPool)
                    {
                        sharedPool = info.SharedSystemBytes;
                    }
                }

                string arch = info.D3d12Supported == 0
                    ? "D3D12 Architecture Unsupported"
                    : (info.Uma != 0
                        ? (info.CacheCoherentUma != 0 ? "Integrated UMA (Cache-Coherent)" : "Integrated UMA (Non-Coherent)")
                        : "Discrete / Non-UMA");
                string budget = info.LocalBudgetSupported != 0
                    ? $"{FormatBytes(info.LocalUsageBytes)} / {FormatBytes(info.LocalBudgetBytes)}"
                    : "Unsupported";

                Adapters.Add(new AdapterCardItem
                {
                    Title = $"GPU {info.AdapterIndex} · {info.Description}",
                    ArchitectureText = $"{arch} · VRAM {FormatBytes(info.DedicatedVideoBytes)} + Shared {FormatBytes(info.SharedSystemBytes)}",
                    LocalBudgetText = $"Local DXGI segment: {budget}",
                    PressureText = $"Pressure: {adv.PressureLevel}",
                    RecommendationText = $"Advisory: {adv.Action} — {adv.Reason}"
                });
            }

            ulong inUse = totalSysRam > availSysRam ? totalSysRam - availSysRam : 0;
            double loadPct = totalSysRam > 0 ? (double)inUse / totalSysRam * 100.0 : 0.0;
            ulong combinedPhysical = totalSysRam + distinctVram;

            CombinedMemoryHeadline =
                $"Combined Physical Hardware Memory (RAM + VRAM): {FormatBytes(combinedPhysical)}";
            SystemRamSummary =
                $"Host RAM: {FormatBytes(inUse)} in use / {FormatBytes(totalSysRam)} total ({loadPct:F0}%) · {FormatBytes(availSysRam)} available";
            VramSummary =
                $"Distinct Dedicated VRAM across Hardware GPUs: {FormatBytes(distinctVram)}";
            SharedPoolSummary =
                $"WDDM Shared GPU Pool: {FormatBytes(sharedPool)} (host-RAM backed, not added physical VRAM)";
            StatusMessage = "Live telemetry updated via unifierRam_sdk.dll.";
        }
        catch (Exception ex)
        {
            DataSourceLabel = "Unavailable";
            StatusMessage = $"Telemetry degraded gracefully: {ex.Message}";
        }
    }

    private static string FormatBytes(ulong bytes)
    {
        const double kGiB = 1024.0 * 1024.0 * 1024.0;
        const double kMiB = 1024.0 * 1024.0;
        if (bytes >= (ulong)kGiB) return $"{bytes / kGiB:F2} GiB";
        if (bytes >= (ulong)kMiB) return $"{bytes / kMiB:F2} MiB";
        return $"{bytes} B";
    }

    private void SetField<T>(ref T field, T value, [CallerMemberName] string? propertyName = null)
    {
        if (!Equals(field, value))
        {
            field = value;
            PropertyChanged?.Invoke(this, new PropertyChangedEventArgs(propertyName));
        }
    }

    public void Dispose()
    {
        _nativeCtx?.Dispose();
        _nativeCtx = null;
    }
}
