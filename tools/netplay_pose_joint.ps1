# Settles a contradiction between two earlier scripts of mine on the SAME data: one reported
# median |pw - tgt| = 2.2 units, the other a median along-track projection of -20.6 units.
# A projection can never exceed the vector it comes from, so at least one was wrong.
#
# Everything here is computed from ONE line on ONE machine at ONE instant:
#   pw=(x,y,z)   where this machine draws the remote kart (after smoothing + dead reckoning)
#   tgt=(x,y,z)  raw snapshot from the owner, i.e. the owner's real position when it sent it
#                (verified in NetPuppet.cpp: printed straight from mTargetPos, unmodified)
# Heading comes from consecutive tgt values, which is the owner's own real displacement -
# a direction needs no fine sampling, only a magnitude would.
$ErrorActionPreference = 'Stop'

function Stats([string]$name, $list) {
    if ($list.Count -lt 3) { Write-Host "   $name : n=$($list.Count) (too few)"; return }
    $s = $list | Sort-Object
    Write-Host ("   {0,-22} n={1,4}  median {2,7:N1}  p10 {3,7:N1}  p90 {4,7:N1}  max {5,7:N1}" -f `
        $name, $list.Count, $s[[int]($s.Count * 0.5)], $s[[int]($s.Count * 0.1)], $s[[int]($s.Count * 0.9)], $s[$s.Count - 1])
}

foreach ($p in @(@('host\logs\Spaghetti Kart.log', 'HOST'), @('client\logs\Spaghetti Kart.log', 'CLIENT'))) {
    $allMag = New-Object System.Collections.Generic.List[double]
    $mvMag = New-Object System.Collections.Generic.List[double]
    $mvAlong = New-Object System.Collections.Generic.List[double]
    $mvCross = New-Object System.Collections.Generic.List[double]
    $prev = $null
    foreach ($line in Get-Content $p[0]) {
        if ($line -notmatch '\[PuppetDbg\]') { continue }
        $w = [regex]::Match($line, 'pw=\((-?\d+),(-?\d+),(-?\d+)\)')
        $g = [regex]::Match($line, 'tgt=\((-?\d+),(-?\d+),(-?\d+)\)')
        if (-not ($w.Success -and $g.Success)) { continue }
        $tx = [double]$g.Groups[1].Value; $tz = [double]$g.Groups[3].Value
        $px = [double]$w.Groups[1].Value; $pz = [double]$w.Groups[3].Value
        $dx = $px - $tx; $dz = $pz - $tz
        $d = [Math]::Sqrt($dx * $dx + $dz * $dz)
        $allMag.Add($d)
        if ($null -ne $prev) {
            $hx = $tx - $prev[0]; $hz = $tz - $prev[1]
            $hl = [Math]::Sqrt($hx * $hx + $hz * $hz)
            if ($hl -gt 3.0) {
                $along = ($dx * $hx + $dz * $hz) / $hl
                $mvAlong.Add($along)
                $mvMag.Add($d)
                $mvCross.Add([Math]::Sqrt([Math]::Max(0.0, $d * $d - $along * $along)))
            }
        }
        $prev = @($tx, $tz)
    }
    Write-Host ''
    Write-Host "=== $(& { $p[1] })  pw minus tgt (drawn minus true) ==="
    Stats '|error| ALL samples' $allMag
    Stats '|error| owner moving' $mvMag
    Stats 'along-track (signed)' $mvAlong
    Stats 'across-track' $mvCross
    # Every projection must be inside its own vector. If this fails the script is broken.
    $bad = 0
    for ($i = 0; $i -lt $mvAlong.Count; $i++) { if ([Math]::Abs($mvAlong[$i]) -gt $mvMag[$i] + 0.01) { $bad++ } }
    Write-Host ("   sanity: projections exceeding their own vector: $bad (must be 0)")
    $neg = @($mvAlong | Where-Object { $_ -lt 0 }).Count
    if ($mvAlong.Count -gt 0) {
        Write-Host ("   drawn BEHIND truth: {0} of {1} ({2:P0})" -f $neg, $mvAlong.Count, ($neg / $mvAlong.Count))
        Write-Host ("   |error| beyond the 6.0 contact band: {0} of {1} ({2:P0})" -f `
            @($mvMag | Where-Object { $_ -gt 6.0 }).Count, $mvMag.Count, `
            (@($mvMag | Where-Object { $_ -gt 6.0 }).Count / [Math]::Max(1, $mvMag.Count)))
    }
}
