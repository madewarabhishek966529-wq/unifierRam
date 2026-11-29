using System;
using System.Runtime.InteropServices;
using Microsoft.Win32.SafeHandles;

namespace UnifierRam.Desktop.Interop;

internal enum UnifierRamStatus : int
{
    Ok = 0,
    InvalidArg = 1,
    UnsupportedVersion = 2,
    OutOfRange = 3,
    ProbeFailed = 4,
    SafetyBlocked = 5
}

internal enum UnifierRamPressureLevel : int
{
    Unknown = 0,
    Normal = 1,
    Warning = 2,
    Critical = 3
}

internal enum UnifierRamRecommendationAction : int
{
    None = 0,
    ReuseOwnedResources = 1,
    ReleaseUnusedResources = 2,
    AvoidSharedMemoryGrowth = 3
}

[StructLayout(LayoutKind.Sequential, CharSet = CharSet.Ansi)]
internal struct UnifierRamAdapterInfo
{
    public uint AdapterIndex;
    public uint VendorId;
    public uint DeviceId;
    public uint LuidLow;
    public int LuidHigh;
    public ulong DedicatedVideoBytes;
    public ulong DedicatedSystemBytes;
    public ulong SharedSystemBytes;
    public byte IsSoftware;
    public byte D3d12Supported;
    public byte Uma;
    public byte CacheCoherentUma;
    public byte LocalBudgetSupported;
    public byte NonLocalBudgetSupported;
    public ulong LocalBudgetBytes;
    public ulong LocalUsageBytes;
    public ulong NonLocalBudgetBytes;
    public ulong NonLocalUsageBytes;
    [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 128)]
    public string Description;
}

[StructLayout(LayoutKind.Sequential, CharSet = CharSet.Ansi)]
internal struct UnifierRamAdvisory
{
    public uint AdapterIndex;
    public UnifierRamPressureLevel PressureLevel;
    public UnifierRamRecommendationAction Action;
    public byte AllowSharedMemoryIncrease;
    public byte SystemRamCriticallyLow;
    public ulong SystemTotalPhysicalBytes;
    public ulong SystemAvailablePhysicalBytes;
    [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 256)]
    public string Reason;
}

internal sealed class SafeUnifierRamContextHandle : SafeHandleZeroOrMinusOneIsInvalid
{
    private SafeUnifierRamContextHandle() : base(true) { }

    protected override bool ReleaseHandle()
    {
        NativeSdkInterop.DestroyContext(handle);
        return true;
    }
}

internal static partial class NativeSdkInterop
{
    public const uint ApiVersion = 1;
    private const string DllName = "unifierRam_sdk.dll";

    [DllImport(DllName, EntryPoint = "unifierram_create", CallingConvention = CallingConvention.Cdecl, CharSet = CharSet.Ansi)]
    public static extern UnifierRamStatus CreateContext(
        uint apiVersion,
        string? profileName,
        out SafeUnifierRamContextHandle context);

    [DllImport(DllName, EntryPoint = "unifierram_destroy", CallingConvention = CallingConvention.Cdecl)]
    public static extern void DestroyContext(IntPtr context);

    [DllImport(DllName, EntryPoint = "unifierram_get_adapter_count", CallingConvention = CallingConvention.Cdecl)]
    public static extern UnifierRamStatus GetAdapterCount(
        SafeUnifierRamContextHandle context,
        out uint count);

    [DllImport(DllName, EntryPoint = "unifierram_get_adapter_info", CallingConvention = CallingConvention.Cdecl, CharSet = CharSet.Ansi)]
    public static extern UnifierRamStatus GetAdapterInfo(
        SafeUnifierRamContextHandle context,
        uint adapterIndex,
        out UnifierRamAdapterInfo info);

    [DllImport(DllName, EntryPoint = "unifierram_evaluate_advisory", CallingConvention = CallingConvention.Cdecl, CharSet = CharSet.Ansi)]
    public static extern UnifierRamStatus EvaluateAdvisory(
        SafeUnifierRamContextHandle context,
        uint adapterIndex,
        out UnifierRamAdvisory advisory);
}
