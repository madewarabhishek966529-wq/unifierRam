param(
    [int]$AdapterIndex = 0,
    [int]$Iterations = 30,
    [int]$BufferSizeKb = 1024,
    [int]$WorkingSetBuffers = 4,
    [string]$Profile = "Balanced",
    [string]$TraceOutput = "out\traces\unifierRam_gpu.etl",
    [string]$CliPath = "build\unifierRam_cli.exe"
)

$ErrorActionPreference = "Stop"

if (-not (Test-Path $CliPath)) {
    throw "CLI executable not found at $CliPath. Build the native project first."
}

$wpr = Get-Command wpr.exe -ErrorAction SilentlyContinue
$traceDir = Split-Path -Parent $TraceOutput
if ($traceDir -and -not (Test-Path $traceDir)) {
    New-Item -ItemType Directory -Path $traceDir -Force | Out-Null
}

if ($wpr) {
    Write-Host "Starting Windows Performance Recorder (GPU profile)..."
    & $wpr.Source -start GPU -filemode
} else {
    Write-Warning "wpr.exe not found on PATH; running experiment benchmark without ETL trace."
}

try {
    & $CliPath --experiment --adapter $AdapterIndex --iterations $Iterations --size-kb $BufferSizeKb --buffers $WorkingSetBuffers --profile $Profile
} finally {
    if ($wpr) {
        Write-Host "Stopping WPR capture -> $TraceOutput"
        & $wpr.Source -stop $TraceOutput
    }
}
