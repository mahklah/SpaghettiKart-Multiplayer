# Correlation check for the puppet step jitter: is the drawn motion PULSING
# (amplitude varies at constant time) or merely SAMPLED irregularly (the step
# tracks the frame time, so speed is constant in real time)?
#
# Why it matters: B2's predictor advances by ticks, so its correctness must be
# judged in real time. A step of 29 units after a 50 ms frame is not a jump; a
# step of 29 after 33 ms is double speed. The two look identical to the eye as
# "steppy", but only the second is a predictor bug.
#
# Reports per machine/slot/follow value:
#   - speed in units/ms (step/dt) median, p90 and its CV   -> low CV = continuous
#   - correlation(step, dt)                                  -> ~1 means time-driven
#
# Usage: powershell -File tools\netplay_step_speed.ps1 [-Dir netplay]

param(
    [string]$Dir = (Join-Path (Split-Path $PSScriptRoot -Parent) 'netplay'),
    [double]$MinSpeed = 0.5,
    [double]$MaxDt = 200.0,
    [double]$MaxStep = 60.0,
    [int]$ShowSample = 0
)

$ErrorActionPreference = 'Stop'

function ClockMs([string]$line) {
    $m = [regex]::Match($line, '^\[(\d\d):(\d\d):(\d\d)\.(\d\d\d)\]')
    if (-not $m.Success) { return $null }
    return (([int]$m.Groups[1].Value * 3600 + [int]$m.Groups[2].Value * 60 + [int]$m.Groups[3].Value) * 1000) +
           [int]$m.Groups[4].Value
}

foreach ($p in @(@('host', 'HOST   draws Luigi '), @('client', 'CLIENT draws Mario'))) {
    $log = Join-Path (Join-Path $Dir $p[0]) 'logs\Spaghetti Kart.log'
    Write-Host ''
    if (-not (Test-Path $log)) { Write-Host "=== $($p[1]) === missing $log"; continue }
    $rows = @(Get-Content $log | Where-Object { $_ -match '\[PuppetDbg\]' })
    Write-Host ("=== {0} ===" -f $p[1])

    # Buckets keyed slot|follow
    $buckets = @{}
    foreach ($r in $rows) {
        $slotM = [regex]::Match($r, 'slot(\d+)')
        $posM = [regex]::Match($r, 'pw=\((-?\d+),(-?\d+),(-?\d+)\)')
        $spdM = [regex]::Match($r, 'spd=\s*(-?[0-9]+(?:\.[0-9]+)?)')
        $fM = [regex]::Match($r, 'follow=\s*(\d+)')
        $ms = ClockMs $r
        if (-not ($slotM.Success -and $posM.Success -and $spdM.Success -and $null -ne $ms)) { continue }
        $key = $slotM.Groups[1].Value + '|' + $(if ($fM.Success) { $fM.Groups[1].Value } else { '-1' })
        if (-not $buckets.ContainsKey($key)) { $buckets[$key] = New-Object System.Collections.Generic.List[object] }
        $buckets[$key].Add([pscustomobject]@{
            Slot = [int]$slotM.Groups[1].Value
            Ms = $ms
            X = [double]$posM.Groups[1].Value
            Z = [double]$posM.Groups[3].Value
            Moving = [double]$spdM.Groups[1].Value -ge $MinSpeed
            Follow = if ($fM.Success) { [int]$fM.Groups[1].Value } else { -1 }
        })
    }

    foreach ($key in ($buckets.Keys | Sort-Object)) {
        $s = $buckets[$key]
        if ($s.Count -lt 100) { continue }
        $steps = New-Object System.Collections.Generic.List[double]
        $dts = New-Object System.Collections.Generic.List[double]
        $speeds = New-Object System.Collections.Generic.List[double]
        $sample = New-Object System.Collections.Generic.List[string]
        for ($i = 1; $i -lt $s.Count; $i++) {
            if (-not ($s[$i].Moving -and $s[$i - 1].Moving)) { continue }
            $dt = [double]($s[$i].Ms - $s[$i - 1].Ms)
            if ($dt -le 0 -or $dt -gt $MaxDt) { continue }
            $d = [Math]::Sqrt(($s[$i].X - $s[$i - 1].X) * ($s[$i].X - $s[$i - 1].X) +
                              ($s[$i].Z - $s[$i - 1].Z) * ($s[$i].Z - $s[$i - 1].Z))
            if ($d -le 0.5 -or $d -gt $MaxStep) { continue }
            $steps.Add($d); $dts.Add($dt); $speeds.Add($d / $dt)
            if ($ShowSample -gt 0 -and $sample.Count -lt $ShowSample) {
                $sample.Add(("{0,5} ms  step={1,5:N1}  {2,5:N2} u/ms" -f $dt, $d, ($d / $dt)))
            }
        }
        $n = $steps.Count
        if ($n -lt 30) { Write-Host ("  {0}  n={1} too few" -f $key, $n); continue }
        $sl = $steps | Sort-Object
        $sp = $speeds | Sort-Object
        $sMean = ($speeds | Measure-Object -Average).Average
        $sVar = (($speeds | ForEach-Object { ($_ - $sMean) * ($_ - $sMean) }) | Measure-Object -Sum).Sum / $n
        $sSd = [Math]::Sqrt($sVar)
        # Pearson correlation between step and dt: 1.0 = the draw follows real time.
        $mS = ($steps | Measure-Object -Average).Average
        $mD = ($dts | Measure-Object -Average).Average
        $cov = 0.0; $vS = 0.0; $vD = 0.0
        for ($i = 0; $i -lt $n; $i++) {
            $a = $steps[$i] - $mS; $b = $dts[$i] - $mD
            $cov += $a * $b; $vS += $a * $a; $vD += $b * $b
        }
        $corr = if ($vS -gt 0 -and $vD -gt 0) { $cov / [Math]::Sqrt($vS * $vD) } else { 0 }
        Write-Host ("  {0}  n={1,5}  dt median={2,3:N0}ms  speed={3,4:N2} u/ms (CV {4:P0})  corr(step,dt)={5:N2}" -f `
            $key, $n, ($dts | Sort-Object)[[int]($n * 0.5)], $sp[[int]($n * 0.5)], ($sSd / [Math]::Max(0.001, $sMean)), $corr)
        if ($sample.Count -gt 0) {
            Write-Host '    -- sample --'
            foreach ($l in $sample) { Write-Host ('    ' + $l) }
        }
    }
}
