# Measures the thing the EYE sees: the per-frame step of a drawn puppet kart.
#
# Why this exists: after B2 the probe's `rawerr` became tautological at 100 %
# (followAlpha = 1 closes onto its own estimate in one tick, so it reports 0.0 by
# construction) - it can no longer tell a smooth draw from a pulsing one. The
# rubber band is a step-SIZE property: a kart at constant speed must advance the
# same distance every frame. Any alternation (step, then nothing, then 2x step)
# is the pulse, whatever the error curve says.
#
# Steps are computed between consecutive PuppetDbg rows of the same slot
# (gNetPuppetDebugEvery = 1 in these runs, so ~33 ms apart) in the drawn XZ
# position, restricted to frames where the kart is actually moving. Report the
# median, p99 and the coefficient of variation: high CV = the draw pulses;
# CV ~ 0 at a steady speed = continuous motion.
#
# Usage: powershell -File tools\netplay_step_jitter.ps1 [-Dir netplay]

param(
    [string]$Dir = (Join-Path (Split-Path $PSScriptRoot -Parent) 'netplay'),
    [double]$MinSpeed = 0.5,
    [double]$MaxStep = 60.0 # a real step at kart speed is ~8-16 units; beyond that is a snapshot jump
)

$ErrorActionPreference = 'Stop'

foreach ($p in @(@('host', 'HOST   draws Luigi '), @('client', 'CLIENT draws Mario'))) {
    $log = Join-Path (Join-Path $Dir $p[0]) 'logs\Spaghetti Kart.log'
    Write-Host ''
    if (-not (Test-Path $log)) { Write-Host "=== $($p[1]) === missing $log"; continue }

    # Two passes: every row for continuity (so a skipped row cannot create a fake
    # step), and a moving flag for which pairs count.
    $all = @(Get-Content $log | Where-Object { $_ -match '\[PuppetDbg\]' })
    $samples = @{}
    $emitted = 0
    foreach ($r in $all) {
        $slotM = [regex]::Match($r, 'slot(\d+)')
        $posM = [regex]::Match($r, 'pw=\((-?\d+),(-?\d+),(-?\d+)\)')
        $spdM = [regex]::Match($r, 'spd=\s*(-?[0-9]+(?:\.[0-9]+)?)')
        $fM = [regex]::Match($r, 'follow=\s*(\d+)')
        if (-not ($slotM.Success -and $posM.Success -and $spdM.Success)) { continue }
        $slot = [int]$slotM.Groups[1].Value
        $x = [double]$posM.Groups[1].Value
        $z = [double]$posM.Groups[3].Value
        $moving = [double]$spdM.Groups[1].Value -ge $MinSpeed
        $follow = if ($fM.Success) { [int]$fM.Groups[1].Value } else { -1 }
        if (-not $samples.ContainsKey($slot)) { $samples[$slot] = New-Object System.Collections.Generic.List[object] }
        $samples[$slot].Add([pscustomobject]@{ X = $x; Z = $z; Moving = $moving; Follow = $follow })
        $emitted++
    }
    Write-Host ("=== {0} ===  rows={1}" -f $p[1], $emitted)

    foreach ($slot in ($samples.Keys | Sort-Object)) {
        $s = $samples[$slot]
        if ($s.Count -lt 50) { continue }
        # Group steps by follow value: the same 8/16 alternation can only be
        # attributed to a setting if the steps are split by it.
        $byFollow = @{}
        for ($i = 1; $i -lt $s.Count; $i++) {
            if (-not ($s[$i].Moving -and $s[$i - 1].Moving)) { continue }
            $d = [Math]::Sqrt(($s[$i].X - $s[$i - 1].X) * ($s[$i].X - $s[$i - 1].X) +
                              ($s[$i].Z - $s[$i - 1].Z) * ($s[$i].Z - $s[$i - 1].Z))
            if ($d -le 0.5 -or $d -gt $MaxStep) { continue } # parked / teleport
            $f = $s[$i].Follow
            if (-not $byFollow.ContainsKey($f)) { $byFollow[$f] = New-Object System.Collections.Generic.List[double] }
            $byFollow[$f].Add($d)
        }
        foreach ($f in ($byFollow.Keys | Sort-Object)) {
            $v = $byFollow[$f]
            if ($v.Count -lt 20) {
                Write-Host ("  slot{0} follow={1,3}  steps={2,4}  (too few - slider drag step)" -f $slot, $f, $v.Count)
                continue
            }
            $arr = $v | Sort-Object
            $mean = ($v | Measure-Object -Average).Average
            $var = (($v | ForEach-Object { ($_ - $mean) * ($_ - $mean) }) | Measure-Object -Sum).Sum / $v.Count
            $sd = [Math]::Sqrt($var)
            $cv = if ($mean -gt 0) { $sd / $mean } else { 0 }
            # Share of steps at 2x the median = the old "one snapshot covers two
            # ticks" signature, the pulse the eye reads as rubber banding.
            $med = $arr[[int]($arr.Count * 0.5)]
            $doubles = ($v | Where-Object { $_ -gt 1.7 * $med }).Count
            Write-Host ("  slot{0} follow={1,3}  n={2,5}  step median={3,4:N1} p99={4,4:N1} max={5,4:N1}  mean={6,4:N1} sd={7,4:N1}  CV={8:P0}  doubles={9:P0}" -f `
                $slot, $f, $v.Count, $med, $arr[[int]($arr.Count * 0.99)], $arr[$arr.Count - 1], $mean, $sd, $cv, ($doubles / $v.Count))
        }
    }
}
