# Reads the in-engine puppet error directly instead of reconstructing it. rawerr= is computed
# inside UpdatePuppets from the same variables the follow step used (drawn position minus the
# raw snapshot position), so nothing here can get the units, the sampling or the clock wrong -
# each of those three produced exactly one wrong figure earlier in this hunt.
#
# Reference frame: raw snapshot = the owner's real position when it sent it. On loopback
# snapshot age is ~0 ms, so rawerr is the error the player actually sees. On the internet the
# snapshot is itself one hop stale and rawerr UNDERSTATES the real error.
#
# Conditioned on the owner MOVING (raw movement between consecutive snapshots), because while
# the owner is stopped the drawn position is trivially correct, and pooling those samples is
# what made an early read of this look like a benign median of 2 units.
#
# The split is automatic: the game logs "[NetCfg] remote-follow A -> B raceT=..." the frame a
# Developer slider like "Remote Kart Follow" changes, so one race can A/B a mid-race-tunable
# cvar with no hand-recorded timestamp (a 2026-12-02 owner run flipped 75 -> 100 "around 30 s"
# and nothing recorded it). -SplitMMSS overrides it for a run whose log has no [NetCfg] line.
#
# Usage: powershell -File tools\netplay_pose_lag.ps1 [-Dir netplay] [-SplitMMSS 12:34:56]
#   -SplitMMSS  absolute log time (HH:MM:SS) to split at, overriding the auto-split. The line
#               prefix is the log's own clock, so a wall-clock reading works on one PC.
param(
    [string]$Dir = (Join-Path (Split-Path $PSScriptRoot -Parent) 'netplay'),
    [string]$SplitMMSS = ''
)
$ErrorActionPreference = 'Stop'

function ClockMs([string]$t) {
    $p = $t.Split(':')
    if ($p.Count -eq 3) { return (([int]$p[0] * 3600 + [int]$p[1] * 60 + [int]$p[2]) * 1000) }
    return (([int]$p[0] * 60 + [int]$p[1]) * 1000)
}
# -SplitMMSS wins if given; otherwise the first [NetCfg] line in each log supplies the split.
$manualSplit = if ($SplitMMSS -eq '') { -1 } else { ClockMs $SplitMMSS }

function Stats([string]$name, $list) {
    if ($list.Count -lt 3) { Write-Host "     $name : n=$($list.Count) too few"; return }
    $s = $list | Sort-Object
    Write-Host ("     {0,-16} n={1,5}  median {2,6:N1}  p90 {3,6:N1}  max {4,6:N1}" -f `
        $name, $list.Count, $s[[int]($s.Count * 0.5)], $s[[int]($s.Count * 0.9)], $s[$s.Count - 1])
}

foreach ($p in @(@('host', 'HOST   draws Luigi '), @('client', 'CLIENT draws Mario'))) {
    $log = Join-Path (Join-Path $Dir $p[0]) 'logs\Spaghetti Kart.log'
    if (-not (Test-Path $log)) { Write-Host "   missing $log"; continue }
    $err = New-Object System.Collections.Generic.List[double]
    $lag = New-Object System.Collections.Generic.List[double]
    $lead = New-Object System.Collections.Generic.List[double]
    $cadence = New-Object System.Collections.Generic.List[double]
    $errB = New-Object System.Collections.Generic.List[double]
    $errA = New-Object System.Collections.Generic.List[double]
    $prev = $null; $prevT = 0
    $n = 0; $nRaw = 0
    $split = $autoSplit
    foreach ($line in Get-Content $log) {
        if ($null -eq $autoSplit -and $line -match '\[NetCfg\]') {
            $ct = [regex]::Match($line, '^\[(\d\d):(\d\d):(\d\d)\.(\d\d\d)\]')
            if ($ct.Success) {
                $autoSplit = (([int]$ct.Groups[1].Value * 3600 + [int]$ct.Groups[2].Value * 60 +
                               [int]$ct.Groups[3].Value) * 1000) + [int]$ct.Groups[4].Value
                $split = $autoSplit
            }
        }
        if ($line -notmatch '\[PuppetDbg\]') { continue }
        $n++
        $t = [regex]::Match($line, '^\[(\d\d):(\d\d):(\d\d)\.(\d\d\d)\]')
        $rw = [regex]::Match($line, 'rawerr=\s*([0-9.]+)')
        $ld = [regex]::Match($line, 'lead=\s*([0-9.]+)')
        $g = [regex]::Match($line, 'tgt=\((-?\d+),(-?\d+),(-?\d+)\)')
        if (-not ($t.Success -and $g.Success)) { continue }
        $ms = (([int]$t.Groups[1].Value * 3600 + [int]$t.Groups[2].Value * 60 + [int]$t.Groups[3].Value) * 1000)
        $ms += [int]$t.Groups[4].Value
        $tx = [double]$g.Groups[1].Value; $tz = [double]$g.Groups[3].Value
        # Snapshot arrival: rawerr only changes when a new snapshot lands, so its change
        # timestamps ARE the arrival times. Needs a fine probe grid (gNetPuppetDebugEvery=1);
        # at the old 10-tick grid this measurement is blind above ~6 Hz, which is what made a
        # previous cadence figure look like 167 ms when the code asks for 16 ms.
        if ($null -ne $rw) {
            $v = [double]$rw.Groups[1].Value
            $nRaw++
            if ($null -ne $prev -and [Math]::Abs($v - $prev) -gt 0.4) {
                if ($ms - $prevT -gt 0) { $cadence.Add($ms - $prevT) }
                $prevT = $ms; $prev = $v
            } elseif ($null -eq $prev) { $prev = $v; $prevT = $ms }
            # Owner speed: real displacement of the raw snapshot per unit time.
            $mv = $null
            if ($null -ne $lastTgt) {
                $hx = $tx - $lastTgt[0]; $hz = $tz - $lastTgt[1]
                $hl = [Math]::Sqrt($hx * $hx + $hz * $hz)
                $dt = $ms - $lastMs
                if ($hl -gt 3.0 -and $dt -gt 0) { $mv = $hl / $dt }     # units per ms
            }
            if ($null -ne $mv) {
                $err.Add($v)
                $lag.Add($v / $mv)
                if ($ld.Success) { $lead.Add([double]$ld.Groups[1].Value) }
                if ($split -ge 0) { if ($ms -lt $split) { $errB.Add($v) } else { $errA.Add($v) } }
            }
        }
        $lastTgt = @($tx, $tz); $lastMs = $ms
    }
    Write-Host ''
    Write-Host ("=== {0} ===" -f $p[1])
    Write-Host ("   PuppetDbg lines: {0}   with rawerr=: {1}" -f $n, $nRaw)
    if ($nRaw -eq 0) { Write-Host '   build too old: no rawerr= field. Re-sync the instance exes.'; continue }
    if ($cadence.Count -gt 3) {
        $sc = $cadence | Sort-Object
        Write-Host ("   snapshot arrival : median {0,5:N0} ms  p90 {1,5:N0} ms  => {2:N1} Hz" -f `
            $sc[[int]($sc.Count * 0.5)], $sc[[int]($sc.Count * 0.9)], (1000.0 / $sc[[int]($sc.Count * 0.5)]))
        Write-Host '     (if this is ~167 ms while kStateIntervalMs is 16, the probe grid is too coarse: set gNetPuppetDebugEvery 1)'
    }
    if ($split -ge 0 -and ($errB.Count -ge 3 -or $errA.Count -ge 3)) {
        $splitLabel = if ($manualSplit -ge 0) { "$SplitMMSS (manual)" } else { 'auto, [NetCfg]' }
        Write-Host "   split at $splitLabel :"
        Stats 'before' $errB
        Stats 'after' $errA
    } elseif ($manualSplit -lt 0) {
        Write-Host '   no [NetCfg] line in this log: whole-race stats only (no mid-race follow change observed)'
    }
    Stats 'rawerr (units)' $err
    Stats 'lead applied' $lead
    Stats 'lag behind owner' $lag
    if ($lag.Count -ge 3) {
        $sl = $lag | Sort-Object
        Write-Host ("   => TIME BEHIND OWNER: median {0:N0} ms   p90 {1:N0} ms" -f `
            $sl[[int]($sl.Count * 0.5)], $sl[[int]($sl.Count * 0.9)])
    }
}
