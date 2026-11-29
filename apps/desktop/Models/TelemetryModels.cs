using System.Collections.Generic;
using System.Text.Json.Serialization;

namespace UnifierRam.Desktop.Models;

internal sealed class ServiceAdapterDto
{
    [JsonPropertyName("index")]
    public uint Index { get; set; }

    [JsonPropertyName("description")]
    public string Description { get; set; } = string.Empty;

    [JsonPropertyName("uma")]
    public bool Uma { get; set; }

    [JsonPropertyName("cacheCoherentUma")]
    public bool CacheCoherentUma { get; set; }

    [JsonPropertyName("localSupported")]
    public bool LocalSupported { get; set; }

    [JsonPropertyName("localBudgetBytes")]
    public ulong LocalBudgetBytes { get; set; }

    [JsonPropertyName("localUsageBytes")]
    public ulong LocalUsageBytes { get; set; }

    [JsonPropertyName("pressure")]
    public string Pressure { get; set; } = "Unknown";

    [JsonPropertyName("action")]
    public string Action { get; set; } = "None";

    [JsonPropertyName("allowSharedGrowth")]
    public bool AllowSharedGrowth { get; set; }
}

internal sealed class ServiceSnapshotDto
{
    [JsonPropertyName("available")]
    public bool Available { get; set; }

    [JsonPropertyName("sequenceId")]
    public ulong SequenceId { get; set; }

    [JsonPropertyName("profile")]
    public string Profile { get; set; } = "Balanced";

    [JsonPropertyName("systemRamValid")]
    public bool SystemRamValid { get; set; }

    [JsonPropertyName("totalPhysicalBytes")]
    public ulong TotalPhysicalBytes { get; set; }

    [JsonPropertyName("availablePhysicalBytes")]
    public ulong AvailablePhysicalBytes { get; set; }

    [JsonPropertyName("memoryLoadPercent")]
    public uint MemoryLoadPercent { get; set; }

    [JsonPropertyName("adapters")]
    public List<ServiceAdapterDto> Adapters { get; set; } = new();
}

public sealed class AdapterCardItem
{
    public string Title { get; init; } = string.Empty;
    public string ArchitectureText { get; init; } = string.Empty;
    public string LocalBudgetText { get; init; } = string.Empty;
    public string PressureText { get; init; } = string.Empty;
    public string RecommendationText { get; init; } = string.Empty;
}
