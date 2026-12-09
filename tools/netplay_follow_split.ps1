# Splits [PuppetDbg] rows by the follow= value each row actually ran with, instead of by
# wall-clock split. That is the honest A/B for a slider: the 2026-12-02 run changed
# 75 -> 82 -> 90 -> 100 within 130 ms of dragging, and a time split attributes the drag
# steps to whichever half it happens to start in. Grouping by the resolved value cannot.
#
# Also measures the snapshot interval from distinct tgt= changes per slot - the value the
# follow step actually received, so the earlier "200 ms cadence" estimate from rawerr drift
# (polluted by the lead changing the drawn pose between snapshots) is not trusted.
#
# Usage: powershell -File tools\netplay_follow_split.ps1 [-Dir netplay]

param(
    [string]$Dir = (Join-Path (Split-Path $PSScriptRoot -Parent) 'netplay'),
    [double]$MinSpeed = 0.5   # spd= is units/frame; below this the owner is effectively parked
)

$ErrorActionPreference = 'Stop'

function ClockMs([string]$stamp, [string]$sub) {
    return (([int]$stamp * 3600 + [int]($sub.Split(':')[0]) * 60 + [int]$sub.Split(':')[1]) * 1000) +
           [int]$sub.Split(':')[2]
}

foreach ($p in @(@('host', 'HOST   draws Luigi '), @('client', 'CLIENT draws Mario'))) {
    $log = Join-Path (Join-Path $Dir $p[0]) 'logs\Spaghetti Kart.log'
    Write-Host ''
    if (-not (Test-Path $log)) { Write-Host "=== $($p[1]) === missing $log"; continue }
    $rows = @(Get-Content $log | Where-Object { $_ -match '\[PuppetDbg\]' })
    Write-Host ("=== {0} ===  rows={1}" -f $p[1], $rows.Count)

    $byFollow = @{}
    foreach ($r in $rows) {
        $fm = [regex]::Match($r, 'follow=\s*(\d+)')
        if (-not $fm.Success) { continue }
        $f = [int]$fm.Groups[1].Value
        if (-not $byFollow.ContainsKey($f)) { $byFollow[$f] = New-Object System.Collections.Generic.List[string] }
        $byFollow[$f].Add($r)
    }
    foreach ($f in ($byFollow.Keys | Sort-Object)) {
        $all = $byFollow[$f]
        $moving = @($all | Where-Object {
            $sm = [regex]::Match($_, 'spd=\s*(-?[0-9]+(?:\.[0-9]+)?)')
            $sm.Success -and [double]$sm.Groups[1].Value -ge $MinSpeed
        })
        $raw = @($moving | ForEach-Object { [double][regex]::Match($_, 'rawerr=\s*([0-9.]+)').Groups[1].Value })
        $lead = @($moving | ForEach-Object { [double][regex]::Match($_, 'lead=\s*([0-9.]+)').Groups[1].Value })
        if ($raw.Count -ge 3) {
            $s = $raw | Sort-Object
            $sl = $lead | Sort-Object
            Write-Host ("  follow={0,3}  total={1,5} moving={2,5}  rawerr median={3,5:N1} p90={4,5:N1} max={5,5:N1}   lead median={6,4:N1}" -f `
                $f, $all.Count, $moving.Count, $s[[int]($s.Count * 0.5)], $s[[int]($s.Count * 0.9)], $s[$s.Count - 1],
                $sl[[int]($sl.Count * 0.5)])
        } else {
            Write-Host ("  follow={0,3}  total={1,5} moving={2,5}  (too few moving samples - slider drag step)" -f `
                $f, $all.Count, $moving.Count)
        }
    }

    # Snapshot interval per slot, from the tgt= value actually applied (unique per snapshot).
    $lastTgt = @{}; $lastMs = @{}; $intervals = @{}
    foreach ($r in $rows) {
        $stamp = [regex]::Match($r, '^\[(\d\d):(\d\d):(\d\d)\.(\d\d\d)\]')
        $slotm = [regex]::Match($r, 'slot(\d+)')
        $tg = [regex]::Match($r, 'tgt=\((-?\d+),(-?\d+),(-?\d+)\)')
        if (-not ($stamp.Success -and $slotm.Success -and $tg.Success)) { continue }
        $slot = [int]$slotm.Groups[1].Value
        $ms = (([int]$stamp.Groups[1].Value * 3600 + [int]$stamp.Groups[2].Value * 60 +
                [int]$stamp.Groups[3].Value) * 1000) + [int]$stamp.Groups[4].Value
        $t = $tg.Groups[1].Value + ',' + $tg.Groups[2].Value + ',' + $tg.Groups[3].Value
        if ($lastTgt.ContainsKey($slot) -and $lastTgt[$slot] -ne $t) {
            if (-not $intervals.ContainsKey($slot)) { $intervals[$slot] = New-Object System.Collections.Generic.List[double] }
            $d = $ms - $lastMs[$slot]
            if ($d -gt 0) { $intervals[$slot].Add($d) }
        }
        $lastTgt[$slot] = $t; $lastMs[$slot] = $ms
    }
    foreach ($slot in ($intervals.Keys | Sort-Object)) {
        $d = $intervals[$slot] | Where-Object { $_ -gt 0 } | Sort-Object
        if ($d.Count -lt 10) { continue }
        Write-Host ("  slot{0}: snapshots={1,5}  interval median={2,4:N0} ms  p90={3,4:N0} ms  => {4:N1} Hz" -f `
            $slot, $d.Count, $d[[int]($d.Count * 0.5)], $d[[int]($d.Count * 0.9)], (1000.0 / [Math]::Max(1, $d[[int]($d.Count * 0.5)])))
    }
}
