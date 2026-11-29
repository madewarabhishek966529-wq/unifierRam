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
    private string _systemRamSummary = "Waiting for telemetry...";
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

    public string SystemRamSummary
    {
        get => _systemRamSummary;
        private set => SetField(ref _systemRamSummary, value);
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
        if (!ok || status != 0)
        {
            StatusMessage = $"Switched local profile to {profileName} (service unavailable: {error})";
        }
        else
        {
            StatusMessage = $"Active profile set to {profileName}.";
        }

        await RefreshAsync(ct);
    }

    public async Task RefreshAsync(CancellationToken ct)
    {
        // Prefer the ACL-secured service host when running; fall back gracefully to direct SDK DLL.
        var (pipeOk, snapshot, _) = await _pipeClient.TryGetSnapshotAsync(ct);
        if (pipeOk && snapshot is not null)
        {
            DataSourceLabel = $"Service IPC (Seq #{snapshot.SequenceId})";
            ActiveProfile = snapshot.Profile;
            SystemRamSummary =
                $"{FormatBytes(snapshot.AvailablePhysicalBytes)} available / " +
                $"{FormatBytes(snapshot.TotalPhysicalBytes)} total ({snapshot.MemoryLoadPercent}% load)";

            Adapters.Clear();
            foreach (var adapter in snapshot.Adapters)
            {
                string arch = adapter.Uma
                    ? (adapter.CacheCoherentUma ? "Integrated UMA (Cache-Coherent)" : "Integrated UMA (Non-Coherent)")
                    : "Discrete / Non-UMA";
                string budget = adapter.LocalSupported
                    ? $"{FormatBytes(adapter.LocalUsageBytes)} / {FormatBytes(adapter.LocalBudgetBytes)}"
                    : "Unsupported";
                Adapters.Add(new AdapterCardItem
                {
                    Title = $"Adapter [{adapter.Index}] {adapter.Description}",
                    ArchitectureText = arch,
                    LocalBudgetText = $"Local segment: {budget}",
                    PressureText = $"Pressure: {adapter.Pressure}",
                    RecommendationText = $"Advisory: {adapter.Action} (AllowSharedGrowth={adapter.AllowSharedGrowth})"
                });
            }
            StatusMessage = "Live telemetry updated via service host.";
            return;
        }

        RefreshViaDirectNativeSdk();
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

            for (uint i = 0; i < count; i++)
            {
                if (NativeSdkInterop.GetAdapterInfo(_nativeCtx, i, out var info) != UnifierRamStatus.Ok ||
                    NativeSdkInterop.EvaluateAdvisory(_nativeCtx, i, out var adv) != UnifierRamStatus.Ok)
                {
                    continue;
                }

                if (i == 0 && adv.SystemTotalPhysicalBytes > 0)
                {
                    double usedPct = 100.0 * (1.0 - ((double)adv.SystemAvailablePhysicalBytes / adv.SystemTotalPhysicalBytes));
                    SystemRamSummary =
                        $"{FormatBytes(adv.SystemAvailablePhysicalBytes)} available / " +
                        $"{FormatBytes(adv.SystemTotalPhysicalBytes)} total ({usedPct:F0}% load)";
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
                    Title = $"Adapter [{info.AdapterIndex}] {info.Description}",
                    ArchitectureText = arch,
                    LocalBudgetText = $"Local segment: {budget}",
                    PressureText = $"Pressure: {adv.PressureLevel}",
                    RecommendationText = $"Advisory: {adv.Action} — {adv.Reason}"
                });
            }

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
