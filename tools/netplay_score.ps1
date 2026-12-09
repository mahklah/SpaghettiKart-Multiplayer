# Throwaway. Scores one race on the metric that is NOT vulnerable to my sampling flaw.
#
# WHY THIS METRIC: [KartContact] lines are written by the overlap test when THAT machine
# itself confirms the two karts touching. They are event-driven, not periodic, so unlike a
# cross-machine POSITION comparison (the PuppetDbg probe fires only every 10 ticks, ~170-210
# ms apart, so matching two machines' position samples against each other mixes in tens of
# units of pure sampling travel) agreement here is a clean statement about whether the two
# machines saw the same collisions.
param([string]$Win = 200)

function Parse([string]$path, [string]$pat) {
    $out = New-Object System.Collections.Generic.List[object]
    foreach ($line in Get-Content $path) {
        if ($line -notmatch $pat) { continue }
        $t = [regex]::Match($line, '^\[(\d\d):(\d\d):(\d\d)\.(\d\d\d)\]')
        if (-not $t.Success) { continue }
        $ms = (([int]$t.Groups[1].Value * 3600 + [int]$t.Groups[2].Value * 60 + [int]$t.Groups[3].Value) * 1000)
        $out.Add([pscustomobject]@{
            Ms  = $ms + [int]$t.Groups[4].Value
            Pen = [double]([regex]::Match($line, 'pen=([0-9.-]+)')).Groups[1].Value
            Rel = [double]([regex]::Match($line, 'relV=([0-9.-]+)')).Groups[1].Value
            Err = [double]([regex]::Match($line, 'err=\s*([0-9]+)')).Groups[1].Value
            Age = [double]([regex]::Match($line, 'age=\s*([0-9]+)').Groups[1].Value)
        })
    }
    return $out
}

$hp = Parse 'host\logs\Spaghetti Kart.log' '\[KartContact\]'
$cp = Parse 'client\logs\Spaghetti Kart.log' '\[KartContact\]'
Write-Host ''
Write-Host "=== CONTACT AGREEMENT (higher = the two machines agree about collisions) ==="
Write-Host "   host detected $($hp.Count) contacts   client detected $($cp.Count)"
$hw = 0; foreach ($x in $hp) { foreach ($y in $cp) { if ([Math]::Abs($x.Ms - $y.Ms) -le $Win) { $hw++; break } } }
$cw = 0; foreach ($y in $cp) { foreach ($x in $hp) { if ([Math]::Abs($x.Ms - $y.Ms) -le $Win) { $cw++; break } } }
Write-Host "   host's contacts also seen by client : $hw of $($hp.Count)"
Write-Host "   client's contacts also seen by host : $cw of $($cp.Count)"
foreach ($p in @(@($hp, 'HOST  '), @($cp, 'CLIENT'))) {
    if ($p[0].Count -eq 0) { continue }
    $s = ($p[0] | ForEach-Object { $_.Pen }) | Sort-Object
    Write-Host ("   {0} penetration: median {1,4:N2}  max {2,4:N2}   (band is 6.0)" -f `
        $p[1], $s[[int]($s.Count * 0.5)], $s[$s.Count - 1])
}

Write-Host ''
Write-Host "=== LOCAL FOLLOW HEALTH (per machine, artifact-free) ==="
foreach ($p in @(@('host\logs\Spaghetti Kart.log', 'HOST  '), @('client\logs\Spaghetti Kart.log', 'CLIENT'))) {
    $rows = Parse $p[0] '\[PuppetDbg\]'
    if ($rows.Count -eq 0) { continue }
    $e = ($rows | ForEach-Object { $_.Err }) | Sort-Object
    $a = ($rows | ForEach-Object { $_.Age }) | Sort-Object
    Write-Host ("   {0} err (rendered vs aim point): median {1,5:N1}  p90 {2,5:N1}   age ms: median {3,4:N0}  p90 {4,4:N0}" -f `
        $p[1], $e[[int]($e.Count * 0.5)], $e[[int]($e.Count * 0.9)], $a[[int]($a.Count * 0.5)], $a[[int]($a.Count * 0.9)])
}

Write-Host ''
Write-Host "=== how fast does a remote kart's true position actually change? ==="
# The aim point moves once per snapshot. Snapshot rate = distinct age resets; approximate by
# counting PuppetDbg rows and the race length, then express per-tick travel.
foreach ($p in @(@('host\logs\Spaghetti Kart.log', 'HOST  '), @('client\logs\Spaghetti Kart.log', 'CLIENT'))) {
    $rows = Parse $p[0] '\[PuppetDbg\]'
    if ($rows.Count -lt 2) { continue }
    $span = ($rows[-1].Ms - $rows[0].Ms) / 1000.0
    Write-Host ("   {0} PuppetDbg rows {1} over {2:N0}s  -> probe every {3:N0} ms" -f `
        $p[1], $rows.Count, $span, ($span * 1000 / ($rows.Count - 1)))
}
