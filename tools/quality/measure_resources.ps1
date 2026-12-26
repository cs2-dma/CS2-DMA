[CmdletBinding()]
param(
    [ValidateRange(3,180)][int]$DurationSeconds = 30,
    [switch]$NoGpu,
    [switch]$Summary
)

# Passive Windows sampling. No requests to the application or its web server.
$ErrorActionPreference = 'Stop'
$binary = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..\x64\Release\KevqDMA.exe')).Path
$app = Get-Process -Name KevqDMA -ErrorAction SilentlyContinue | Where-Object Path -eq $binary | Select-Object -First 1
if (!$app) { throw 'Release is not running in this project.' }
$hash = (Get-FileHash -LiteralPath $binary).Hash
$logical = [Environment]::ProcessorCount
if (!('RuntimeThreadLabels' -as [type])) {
    Add-Type -TypeDefinition @'
using System;
using System.Runtime.InteropServices;
public static class RuntimeThreadLabels {
    [DllImport("kernel32.dll")] static extern IntPtr OpenThread(uint rights, bool inherit, uint tid);
    [DllImport("kernel32.dll")] static extern int GetThreadDescription(IntPtr handle, out IntPtr label);
    [DllImport("kernel32.dll")] static extern bool QueryThreadCycleTime(IntPtr handle, out ulong cycles);
    [DllImport("kernel32.dll")] static extern IntPtr LocalFree(IntPtr memory);
    [DllImport("kernel32.dll")] static extern bool CloseHandle(IntPtr handle);
    public static ulong Cycles(uint tid) {
        var handle = OpenThread(0x0800, false, tid);
        if (handle == IntPtr.Zero) return 0;
        try {
            ulong cycles;
            return QueryThreadCycleTime(handle, out cycles) ? cycles : 0;
        } finally { CloseHandle(handle); }
    }
    public static string Get(uint tid) {
        var handle = OpenThread(0x0800, false, tid); // THREAD_QUERY_LIMITED_INFORMATION
        if (handle == IntPtr.Zero) return "";
        IntPtr label = IntPtr.Zero;
        try {
            return GetThreadDescription(handle, out label) >= 0 ? Marshal.PtrToStringUni(label) : "";
        } catch (EntryPointNotFoundException) { return ""; }
        finally {
            if (label != IntPtr.Zero) LocalFree(label);
            CloseHandle(handle);
        }
    }
}
'@
}

function Get-ThreadSample {
    $snapshot = @{}
    foreach ($t in $app.Threads) {
        try {
            $created = $t.StartTime.ToUniversalTime().Ticks
            $snapshot["$($t.Id)-$created"] = [pscustomobject]@{
                tid=$t.Id; created=$created; cpu_ms=$t.TotalProcessorTime.TotalMilliseconds
                cycles=[RuntimeThreadLabels]::Cycles($t.Id)
            }
        } catch { continue } # A short-lived thread may exit during enumeration.
    }
    return $snapshot
}

$samples = [Collections.Generic.List[object]]::new()
$gpuPaths = @(
    "\GPU Engine(pid_$($app.Id)_*)\Utilization Percentage",
    "\GPU Process Memory(pid_$($app.Id)_*)\Dedicated Usage",
    "\GPU Process Memory(pid_$($app.Id)_*)\Shared Usage"
)
function Add-ResourceSample($Counters) {
    $app.Refresh()
    if ($app.HasExited) { throw 'Application exited during measurement.' }
    $engines = [ordered]@{}
    $gpuMemory = @{}
    foreach ($counter in $Counters) {
        if ($counter.Status -gt 1 -or !($counter.CookedValue -ge 0)) { continue }
        if ($counter.InstanceName -match '_engtype_(.+)$') {
            $name = $Matches[1]
            # Parallel engines may overlap. Keep the busiest engine of each type.
            $engines[$name] = [Math]::Round([Math]::Max([double]$engines[$name], $counter.CookedValue), 3)
        } elseif ($counter.Path -match '\\(dedicated|shared) usage$') {
            $gpuMemory[$Matches[1]] += $counter.CookedValue / 1MB
        }
    }
    $samples.Add([ordered]@{
        elapsed_ms=[Math]::Round($watch.Elapsed.TotalMilliseconds,2)
        cpu_ms=$app.TotalProcessorTime.TotalMilliseconds
        working_set_mib=[Math]::Round($app.WorkingSet64 / 1MB,2)
        private_mib=[Math]::Round($app.PrivateMemorySize64 / 1MB,2)
        handles=$app.HandleCount; threads=$app.Threads.Count
        gpu_pct=$engines; gpu_mib=$gpuMemory
    })
}

$app.Refresh()
$initial = Get-ThreadSample
$main = $initial.Values | Sort-Object created | Select-Object -First 1
$start = [DateTime]::UtcNow
$watch = [Diagnostics.Stopwatch]::StartNew()
Add-ResourceSample $null
if (!$NoGpu -and (Get-Command Get-Counter -ErrorAction SilentlyContinue)) {
    try {
        Get-Counter -Counter $gpuPaths -SampleInterval 1 -MaxSamples $DurationSeconds -ErrorAction SilentlyContinue |
            ForEach-Object { Add-ResourceSample $_.CounterSamples }
    } catch {
        if ($app.HasExited) { throw }
        Write-Warning "GPU counters unavailable. Continuing with process metrics. $_"
    }
}
while ($watch.Elapsed.TotalSeconds -lt $DurationSeconds) {
    Start-Sleep -Milliseconds 1000
    Add-ResourceSample $null
}
$final = Get-ThreadSample
$duration = $samples[-1].elapsed_ms - $samples[0].elapsed_ms
$cpu = $samples[-1].cpu_ms - $samples[0].cpu_ms
$threads = foreach ($key in $final.Keys) {
    $t = $final[$key]
    $ms = $t.cpu_ms - $initial[$key].cpu_ms
    $name = [RuntimeThreadLabels]::Get($t.tid)
    if (!$name -and $t.tid -eq $main.tid) { $name = 'Main (overlay)' }
    $cycles = if ($initial[$key].cycles -and $t.cycles -ge $initial[$key].cycles) {
        $t.cycles - $initial[$key].cycles
    } else { $null }
    if ($ms -gt 0 -or $name -or $cycles -gt 0) {
        [ordered]@{tid=$t.tid; name=$name; cpu_ms=$ms; cores=[Math]::Round($ms/$duration,4); cycles=$cycles}
    }
}
function Get-ResourceStats($Values) {
    $valid = @($Values | Where-Object { $null -ne $_ } | Sort-Object)
    if (!$valid.Count) { return $null }
    [ordered]@{
        count=$valid.Count
        avg=[Math]::Round(($valid | Measure-Object -Average).Average,3)
        p95=$valid[[int][Math]::Ceiling(0.95 * $valid.Count) - 1]
        peak=$valid[-1]
    }
}

# Cycle shares only cover threads present at both endpoints. CPU time for
# the entire process also includes short-lived threads and is reported separately.
$totalCycles = ($threads | ForEach-Object { $_.cycles } | Measure-Object -Sum).Sum
foreach ($t in $threads) {
    $t.cycle_share_pct = if ($totalCycles -and $null -ne $t.cycles) {
        [Math]::Round(100 * $t.cycles / $totalCycles,2)
    } else { $null }
}
$report = [ordered]@{
    sha256=$hash; pid=$app.Id; start_utc=$start.ToString('o'); logical_cpus=$logical; duration_ms=$duration
    cores=[Math]::Round($cpu/$duration,4); cpu_pct=[Math]::Round(100*$cpu/$duration/$logical,3)
    working_set_mib=Get-ResourceStats ($samples | ForEach-Object { $_.working_set_mib })
    private_mib=Get-ResourceStats ($samples | ForEach-Object { $_.private_mib })
    gpu_3d_pct=Get-ResourceStats ($samples | ForEach-Object { $_.gpu_pct['3d'] })
    dedicated_mib=Get-ResourceStats ($samples | ForEach-Object { $_.gpu_mib['dedicated'] })
    shared_mib=Get-ResourceStats ($samples | ForEach-Object { $_.gpu_mib['shared'] })
    threads=@($threads | Sort-Object { $_.cycles } -Descending); samples=$samples
}
$directory = Join-Path $env:LOCALAPPDATA 'KevqDMA\Metrics'
[void][IO.Directory]::CreateDirectory($directory)
$path = Join-Path $directory ("resources-{0}-{1}.json" -f (Get-Date -Format 'yyyyMMdd-HHmmss-fff'),$PID)
$report | ConvertTo-Json -Depth 7 -Compress | Out-File -LiteralPath $path -NoClobber -Encoding utf8
if ($Summary) {
    [pscustomobject]$report | Select-Object pid, duration_ms, cores, cpu_pct, working_set_mib, private_mib,
        gpu_3d_pct, dedicated_mib, shared_mib | Format-List
    $report.threads | ForEach-Object { [pscustomobject]$_ } | Select-Object -First 12 |
        Format-Table tid,name,cycle_share_pct,cpu_ms
}
Write-Output $path
