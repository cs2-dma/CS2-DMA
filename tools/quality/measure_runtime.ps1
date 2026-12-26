[CmdletBinding(DefaultParameterSetName='Live')]
param(
    [Parameter(ParameterSetName='Live')][ValidateRange(1,65535)][int]$Port = 22006,
    [Parameter(ParameterSetName='Live')][ValidateRange(1,600)][int]$WaitSeconds = 300,
    [Parameter(ParameterSetName='Live')][ValidateRange(1,180)][int]$DurationSeconds = 30,
    [Parameter(Mandatory,ParameterSetName='Replay')][string[]]$ReadReport
)

$ErrorActionPreference = 'Stop'

# Independent of the sampled rolling windows. over_4ms overlaps both pass types.
function Get-WorldTimingSummary($From, $To) {
    $groups = [ordered]@{}
    foreach ($key in 'regular','heavy','over_4ms') {
        $a = $From.$key
        $b = $To.$key
        $n = [long]$b.passes - $a.passes
        if ($n -lt 0) { throw 'World counters reset during recording' }
        $result = [ordered]@{ passes=$n; committed=($b.committed - $a.committed) }
        $groups[$key] = $result
        if (!$n) { continue }
        $elapsed = $service = $library = 0L
        $hasLibrary = $null -ne $a.primary.library_us -and $null -ne $b.primary.library_us
        $result.phase_avg_us = [ordered]@{}
        foreach ($phase in 'setup','primary','classification','details','markers') {
            $duration = $b.$phase.elapsed_us - $a.$phase.elapsed_us
            $elapsed += $duration
            $service += $b.$phase.service_us - $a.$phase.service_us
            if ($hasLibrary) { $library += $b.$phase.library_us - $a.$phase.library_us }
            $result.phase_avg_us[$phase] = [Math]::Round($duration / $n, 1)
        }
        # These durations are nested. Outside-service time is wall time, not CPU time.
        $result.avg_us = [Math]::Round($elapsed / $n, 1)
        $result.service_avg_us = [Math]::Round($service / $n, 1)
        $result.outside_service_avg_us = [Math]::Round(($elapsed - $service) / $n, 1)
        if ($hasLibrary) { $result.library_avg_us = [Math]::Round($library / $n, 1) }
    }
    return $groups
}

function Get-ReportSummary($Samples) {
    if (!$Samples.Count) { throw 'Empty diagnostics recording' }
    $first = $Samples[0]
    $last = $Samples[-1]
    $windowEnd = [long]$first.uptime_ms * 1000
    $summary = [ordered]@{
        windows=0; cycles=0; over_budget=0; over_pct=$null; deadline_misses=0; dominant=[ordered]@{}
        groups=[ordered]@{}; gaps=0; stale_samples=0; new_slow_frames=0; pacing_timeouts=0
        web_publications=0; http_p95_ms=$null
        overlay_modes=[ordered]@{}; overlay_transition_ms=0
    }
    $times = [Collections.Generic.List[double]]::new()
    $slowCount = 0L
    $slowTime = [ordered]@{}
    $projectionGap = $null
    $projectionGaps = [Collections.Generic.List[object]]::new()
    $previous = $first
    $segmentStart = $windowEnd
    $segment = $null
    $previousView = $null
    foreach ($sample in $Samples) {
        $p = $sample.pipeline
        $now = [long]$sample.uptime_ms * 1000
        $gap = $sample.uptime_ms - $previous.uptime_ms
        if ($gap -lt 0) { throw 'Recording spans a process restart or is out of order' }
        if ($gap -gt 0 -and $null -ne $sample.http_ms) { $times.Add($sample.http_ms) }
        if ($gap -gt 1250) {
            ++$summary.gaps
            $segmentStart = $now
        }
        # Only whole poll intervals with a visible overlay and no other outcome.
        # An empty field of view also qualifies, so these are observations, not errors.
        $from = $previous.overlay.player_frames
        $to = $sample.overlay.player_frames
        # frame_id is published separately from player_frames and may differ by one.
        $onlyUnprojected = $null -ne $from -and $null -ne $to -and $to.not_projected -gt $from.not_projected
        if ($onlyUnprojected) {
            foreach ($field in $to.PSObject.Properties) {
                if ($field.Name -ne 'not_projected' -and $field.Value -ne $from.($field.Name)) {
                    $onlyUnprojected = $false
                    break
                }
            }
        }
        if ($onlyUnprojected -and $gap -le 1250 -and $sample.overlay.visible -and
            $previous.overlay.visible -and $sample.scene -eq $previous.scene) {
            if ($null -eq $projectionGap) {
                $projectionGap = [ordered]@{from_ms=$previous.elapsed_ms; to_ms=$null; frames=0}
                $projectionGaps.Add($projectionGap)
            }
            $projectionGap.to_ms = $sample.elapsed_ms
            $projectionGap.frames += $to.not_projected - $from.not_projected
        } else {
            $projectionGap = $null
        }
        $view = if (!$sample.overlay.visible) { 'hidden' } elseif ($sample.overlay.menu_open) { 'menu' } else { 'visible' }
        # Count only intervals whose endpoints agree. A hidden overlay intentionally
        # stops presenting, so mixing its idle time into visible FPS is misleading.
        if ($gap -gt 0 -and $gap -le 1250 -and $null -ne $previous.overlay.frame_id -and
            $null -ne $sample.overlay.frame_id -and $null -ne $previous.overlay.visible -and
            $null -ne $sample.overlay.visible) {
            $frames = [long]$sample.overlay.frame_id - [long]$previous.overlay.frame_id
            if ($view -ne $previousView -or $frames -lt 0) {
                $summary.overlay_transition_ms += $gap
            } else {
                if (!$summary.overlay_modes.Contains($view)) {
                    $summary.overlay_modes[$view] = [ordered]@{
                        duration_ms=0L; frames=0L; fps=$null; cpu_sample_ms=0L; avg_cores=$null
                    }
                }
                $modeStats = $summary.overlay_modes[$view]
                $modeStats.duration_ms += $gap
                $modeStats.frames += $frames
                if ($null -ne $sample.cpu_cores) {
                    $modeStats.cpu_sample_ms += $gap
                    $modeStats.avg_cores += $sample.cpu_cores * $gap
                }
            }
        }
        $previousView = $view
        $previous = $sample
        $mode = if ($sample.menu) { 'idle' } else { 'active' }
        $key = "$mode-$view-$($p.data_hz)Hz"
        $identity = "$key-$($sample.scene)-$($p.budget_us)"
        if ($identity -ne $segment) {
            $segment = $identity
            $segmentStart = $now
        }
        if (!$p.fresh) { ++$summary.stale_samples; continue }
        $endUs = $now - $p.age_us
        $beginUs = $endUs - $p.window_us
        if ($p.samples -lt 2 -or $p.window_us -lt 9000000 -or $beginUs -lt ($windowEnd - 999)) { continue }
        $windowEnd = $endUs
        if ($beginUs -lt ($segmentStart - 999)) { $key = 'transition' }
        ++$summary.windows
        $summary.cycles += $p.samples
        $summary.over_budget += $p.over_budget
        $summary.deadline_misses += $p.deadline_misses
        $slowCount += $sample.slow_cycles.count
        foreach ($lane in $sample.slow_cycles.lanes.PSObject.Properties) {
            $summary.dominant[$lane.Name] += $lane.Value.dominant
            if ($null -ne $lane.Value.sum_us) {
                $slowTime[$lane.Name] += [long]$lane.Value.sum_us
            }
        }
        if (!$summary.groups.Contains($key)) {
            $summary.groups[$key] = [ordered]@{
                windows=0; cycles=0; over_budget=0; over_pct=$null; deadline_misses=0; over_16ms=0
                min_hz=$p.effective_hz; max_hz=$p.effective_hz
                min_p95_us=$p.p95_us; max_p95_us=$p.p95_us; max_p99_us=$p.p99_us
            }
        }
        $group = $summary.groups[$key]
        ++$group.windows
        $group.cycles += $p.samples
        $group.over_budget += $p.over_budget
        $group.deadline_misses += $p.deadline_misses
        $group.over_16ms += $p.over_16ms
        $group.min_hz = [Math]::Min([double]$group.min_hz, [double]$p.effective_hz)
        $group.max_hz = [Math]::Max([double]$group.max_hz, [double]$p.effective_hz)
        $group.min_p95_us = [Math]::Min($group.min_p95_us, $p.p95_us)
        $group.max_p95_us = [Math]::Max($group.max_p95_us, $p.p95_us)
        $group.max_p99_us = [Math]::Max($group.max_p99_us, $p.p99_us)
    }
    foreach ($view in $summary.overlay_modes.Keys) {
        $modeStats = $summary.overlay_modes[$view]
        if ($view -ne 'hidden') {
            $modeStats.fps = [Math]::Round(1000.0 * $modeStats.frames / $modeStats.duration_ms, 2)
        }
        if ($modeStats.cpu_sample_ms) {
            $modeStats.avg_cores = [Math]::Round($modeStats.avg_cores / $modeStats.cpu_sample_ms, 4)
        }
    }
    if ($times.Count) {
        $times.Sort()
        $summary.http_p95_ms = $times[[int][Math]::Ceiling(0.95 * $times.Count) - 1]
    }
    $summary.new_slow_frames = $last.overlay.slow_frames - $first.overlay.slow_frames
    $summary.pacing_timeouts = $last.overlay.pacing_timeouts - $first.overlay.pacing_timeouts
    if ($first.world.timing -and $last.world.timing) {
        $summary.world_timing = Get-WorldTimingSummary $first.world.timing $last.world.timing
    }
    # Per-frame counters include short interruptions between polls. Older captures
    # lack these counters and must not be reported as having zero interruptions.
    if ($null -ne $first.overlay.player_frames -and $null -ne $last.overlay.player_frames) {
        $summary.player_frames = [ordered]@{}
        foreach ($field in $last.overlay.player_frames.PSObject.Properties) {
            $summary.player_frames[$field.Name] = $field.Value - $first.overlay.player_frames.($field.Name)
        }
        $summary.rejected_projection_frames = $last.overlay.rejected_projection_frames - $first.overlay.rejected_projection_frames
        $summary.not_projected_intervals = $projectionGaps.ToArray()
    }
    $summary.web_publications = $last.web.sent_packets - $first.web.sent_packets
    # Sum only disjoint windows. Each lane's time includes cycles it did not dominate.
    if ($slowCount -gt 0 -and $slowTime.Count) {
        $summary.slow_cycle_stages = [ordered]@{}
        foreach ($name in $slowTime.Keys) {
            $summary.slow_cycle_stages[$name] = [ordered]@{
                dominant_pct=[Math]::Round(100.0 * $summary.dominant[$name] / $slowCount, 2)
                avg_us_per_slow_cycle=[Math]::Round($slowTime[$name] / $slowCount, 1)
            }
        }
    }
    if ($summary.cycles) {
        $summary.over_pct = [Math]::Round($summary.over_budget * 100.0 / $summary.cycles,2)
        foreach ($group in $summary.groups.Values) {
            $group.over_pct = [Math]::Round($group.over_budget * 100.0 / $group.cycles,2)
        }
    }
    return $summary
}

if ($PSCmdlet.ParameterSetName -eq 'Replay') {
    foreach ($path in $ReadReport) {
        $record = Get-Content -LiteralPath $path -Raw -Encoding UTF8 | ConvertFrom-Json
        [pscustomobject]@{file=$path; build=$record.build; non_overlapping=(Get-ReportSummary $record.samples)}
    }
    return
}

$bin = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..\x64\Release')).Path
$names = @('KevqDMA')
$timer = [Diagnostics.Stopwatch]::StartNew()
$httpHandler = [Net.Http.HttpClientHandler]::new()
$httpHandler.UseProxy = $false
$httpHandler.AllowAutoRedirect = $false
$client = [Net.Http.HttpClient]::new($httpHandler)
$client.Timeout = [TimeSpan]::FromSeconds(2)
$client.MaxResponseContentBufferSize = 262144
$url = "http://127.0.0.1:$Port/api/diagnostics"
$report = [Collections.Generic.List[object]]::new()
$misses = 0
$start = $null
$app = $null
$origin = $null
$previousCpu = $null
$previousStamp = $null
try {
    while ($true) {
        if ($null -eq $start) {
            if ($timer.Elapsed.TotalSeconds -ge $WaitSeconds) { break }
            $app = Get-Process -Name $names -ErrorAction SilentlyContinue |
                Where-Object { $_.Path -eq (Join-Path $bin ($_.Name + '.exe')) } |
                Where-Object { Get-NetTCPConnection -LocalPort $Port -State Listen -OwningProcess $_.Id -ErrorAction SilentlyContinue } |
                Select-Object -First 1
            if (!$app) {
                Start-Sleep -Milliseconds 1000
                continue
            }
        } elseif ($app.HasExited -or ($timer.Elapsed.TotalSeconds - $start) -ge $DurationSeconds) {
            break
        }
        $stamp = $timer.Elapsed.TotalMilliseconds
        try {
            $payload = $client.GetStringAsync($url).GetAwaiter().GetResult()
            $elapsed = $timer.Elapsed.TotalMilliseconds - $stamp
            $d = ConvertFrom-Json -InputObject $payload
            if (!$d.pipeline -or !$d.overlay) { throw 'No diagnostics' }
        } catch {
            ++$misses
            Start-Sleep -Milliseconds 500
            continue
        }
        if ($null -eq $start) { $start = $stamp / 1000 }
        if ($app.HasExited) { break }
        try {
            $app.Refresh()
            $cpuMs = $app.TotalProcessorTime.TotalMilliseconds
            $cpuStamp = $timer.Elapsed.TotalMilliseconds
            $memory = $app.WorkingSet64
        } catch {
            if ($app.HasExited) { break }
            throw
        }
        $cores = if ($null -ne $previousStamp -and $cpuStamp -gt $previousStamp) {
            [Math]::Round(($cpuMs - $previousCpu) / ($cpuStamp - $previousStamp),3)
        } else { $null }
        $previousStamp = $cpuStamp
        $previousCpu = $cpuMs
        if ($null -eq $origin) { $origin = $stamp }
        $report.Add([ordered]@{
            elapsed_ms=[Math]::Round($stamp-$origin,1); cpu_cores=$cores
            working_set_mb=[Math]::Round($memory / 1MB,1)
            uptime_ms=$d.uptime_ms; scene=$d.scene; menu=$d.engine.menu; http_ms=[Math]::Round($elapsed,2)
            engine=$d.engine; players=$d.players; warmup=$d.warmup
            subsystems=$d.subsystems; esp_events=$d.esp_events; world=$d.world
            pipeline=$d.pipeline; stage_stats=$d.stage_stats; slow_cycles=$d.slow_cycles
            overlay=$d.overlay; camera=$d.camera; async_saves=$d.async_saves
            web=$d.webradar; quality=$d.dma.read_quality_1s; service_p95_us=$d.dma.p95_us
            service_p99_us=$d.dma.p99_us; service_samples=$d.dma.recent_count
            service_over_budget=$d.dma.over_budget; service_budget_us=$d.dma.budget_us
        })
        $delay = [Math]::Ceiling(500 - ($timer.Elapsed.TotalMilliseconds - $stamp))
        if ($delay -gt 0) { Start-Sleep -Milliseconds $delay }
    }
} finally {
    $client.Dispose()
}
if (!$report.Count) { Write-Output "No live samples; HTTP misses: $misses"; exit 2 }
$summary = Get-ReportSummary $report
$directory = Join-Path ([Environment]::GetFolderPath('LocalApplicationData')) 'KevqDMA\Metrics'
[void][IO.Directory]::CreateDirectory($directory)
$path = Join-Path $directory ("live-{0}-{1}.json" -f (Get-Date -Format 'yyyyMMdd-HHmmss-fff'),$PID)
$result = [ordered]@{build=$d.build; version=$d.version; http_misses=$misses; count=$report.Count
    duration_ms=$report[-1].elapsed_ms; non_overlapping=$summary; samples=$report}
$result | ConvertTo-Json -Depth 10 -Compress | Out-File -LiteralPath $path -NoClobber -Encoding utf8
Write-Output $path
