# Correlates the two netplay PuppetDbg logs (host + joiner) written by the
# gNetPuppetDebug probe.
#
# Each machine logs its own kart in absolute world space (me=) and the remote
# puppet BOTH in absolute space (pw=) and in its own camera space (fwd/lat/
# ndc=/onframe=). Absolute course coordinates are the shared reference, so the
# two machines' clocks need no synchronisation.
#
# posErr = |puppet as rendered here (pw) minus the same kart's true position as
# its OWN machine reports it (me on the peer log)|. That is the number that
# matters: it is the error the driver actually sees, needs no camera or angle
# convention, and separates a constant lag (fixable by lead/alpha) from a
# swinging error (overshoot - "inconsistent at high speed").
param(
    [string] $HostLog = 'C:\temp\sk-host\logs\Spaghetti Kart.log',
    [string] $JoinLog = 'C:\temp\sk-join\logs\Spaghetti Kart.log',
    [int]    $TopN = 14
)

# Named groups on purpose: this line has 30+ fields and positional $Matches
# indices have already cost two wrong-column readings.
$Rx = '^\[(?<ts>\S+?)\]\s+\[NetPuppet\.cpp:\d+\]\s+\[warning\]\s+\[PuppetDbg\]\s+' +
      'slot(?<slot>\d+) pid(?<pid>\d+) pw=\((?<pwx>-?\d+),(?<pwy>-?\d+),(?<pwz>-?\d+)\) prot=(-?\d+) ' +
      'tgt=\((?<tgtx>-?\d+),(?<tgty>-?\d+),(?<tgtz>-?\d+)\)' +
      ' fwd=\s*(?<fwd>[+-]?\d+) lat=\s*(?<lat>[+-]?\d+) dist=\s*(?<dist>\d+) ang=\s*(?<ang>[+-]?[\d.]+) y=\s*(?<py>-?\d+)' +
      ' ndc=\((?<ndcx>[+-]?[\d.]+),(?<ndcy>[+-]?[\d.]+)\) onframe=(?<onframe>\d+)' +
      '(?: queued=(?<queued>\d+) reload=(?<reload>\d+) refresh=(?<refresh>-?\d+))?' +
      ' err=\s*(?<err>\d+) age=\s*(?<age>\d+)ms draw=(?<draw>\d) incone=(?<incone>\d) rad=(-?\d+) spd=\s*(?<spd>[\d.]+)' +
      ' fov=\s*(?<fov>\d+) asp=\s*([\d.]+) cull=(?<cull>\d+) me=\((?<mx>-?\d+),(?<my>-?\d+),(?<mz>-?\d+)\) myrot=(?<myrot>-?\d+) camrot=(?<camrot>-?\d+)'

function Parse-Log([string] $path, [string] $tag) {
    $rows = @()
    foreach ($line in (Select-String -Path $path -Pattern 'PuppetDbg' | ForEach-Object { $_.Line })) {
        if ($line -match $Rx) {
            $g = $Matches
            $rows += [pscustomobject]@{
                tag     = $tag
                ts      = $g.ts
                tick    = ([datetime]::ParseExact('1900-01-01 ' + $g.ts, 'yyyy-MM-dd HH:mm:ss.fff', $null)).Ticks
                slot    = [int] $g.slot
                pid     = [int] $g.pid
                pwx     = [int] $g.pwx
                pwy     = [int] $g.pwy
                pwz     = [int] $g.pwz
                fwd     = [int] $g.fwd
                lat     = [int] $g.lat
                dist    = [int] $g.dist
                ang     = [double] $g.ang
                # Optional group: logs written before queued=/reload= existed (and
                # the joiner rows on a mixed build) come back $null, so coerce
                # rather than casting.
                onframe = $(if ($g.onframe) { [int] $g.onframe } else { -1 })
                queued  = $(if ($g.queued) { [int] $g.queued } else { -1 })
                reload  = $(if ($g.reload) { [int] $g.reload } else { -1 })
                refresh = $(if ($g.refresh) { [int] $g.refresh } else { -999 })
                err     = [int] $g.err
                age     = [int] $g.age
                draw    = [int] $g.draw
                incone  = [int] $g.incone
                spd     = [double] $g.spd
                fov     = [double] $g.fov
                cull    = [int] $g.cull
                mx      = [int] $g.mx
                mz      = [int] $g.mz
                myrot   = [int] $g.myrot
                camrot  = [int] $g.camrot
            }
        }
    }
    return $rows
}

$H = @(Parse-Log $HostLog 'host')
$J = @(Parse-Log $JoinLog 'join')
"host rows: {0}   join rows: {1}" -f $H.Count, $J.Count
if ($H.Count -eq 0 -or $J.Count -eq 0) {
    'nothing parsed - the probe line format changed; adjust $Rx'
    exit 1
}

"host own-kart spd: mean {0:N1}  max {1}   (units are PER FRAME; x60 ~= units/s)" -f `
    (($H.spd | Measure-Object -Average).Average), (($H.spd | Measure-Object -Maximum).Maximum)
"host cull flag    : {0}   (1 = gNoCulling ON, which forces draw=1 and pins the texture double-buffer)" -f `
    (($H.cull | Sort-Object -Unique) -join '/')
"host draw         : {0}" -f (($H.draw | Group-Object | ForEach-Object { "$($_.Name) x$($_.Count)" }) -join ', ')
"host onframe      : {0}" -f (($H.onframe | Group-Object | ForEach-Object { "$($_.Name) x$($_.Count)" }) -join ', ')
"host age ms       : mean {0:N0}  p95 {1}  max {2}" -f `
    (($H.age | Measure-Object -Average).Average),
    (($H.age | Sort-Object)[[int]($H.Count * 0.95)]), (($H.age | Measure-Object -Maximum).Maximum)

# ---- VERDICT for the model-refresh fix ------------------------------------------------
# reload= is the CVar as the running build saw it, cull= must be 0 for the run to
# mean anything (gNoCulling forces draw=1 and pins the texture double-buffer).
$reloadVals = @($H | ForEach-Object { $_.reload } | Where-Object { $_ -ge 0 } | Sort-Object -Unique)
"host reload flag  : {0}   (1 = force-puppet-model-refresh was ACTIVE)" -f `
    $(if ($reloadVals.Count) { $reloadVals -join '/' } else { 'not logged (build too old)' })
$dropped = @($H | Where-Object { $_.onframe -eq 1 -and $_.queued -eq 0 })
$onScreen = @($H | Where-Object { $_.onframe -eq 1 })
"host queued=0 while onframe=1 : {0} of {1} on-screen samples   <- the renderer dropping a kart the camera DID show" -f `
    $dropped.Count, $onScreen.Count
$notQueued = @($H | Where-Object { $_.queued -eq 0 })
if ($notQueued.Count -gt 0) {
    "  refresh= values among not-queued samples: {0}" -f ((($notQueued.refresh | Sort-Object -Unique) | ForEach-Object { "$_" }) -join ',')
}

# Flicker: how often the puppet walks in and out of the visible frame. Rapid
# toggling at speed is what "very inconsistent" looks like on screen.
$flip = 0
for ($i = 1; $i -lt $H.Count; $i++) {
    if ($H[$i].onframe -ne $H[$i - 1].onframe) { $flip++ }
}
"host onframe toggles between consecutive samples: {0} over {1} samples" -f $flip, ($H.Count - 1)

# Pair each host row with the nearest join row (both clocks tick per frame at
# the same nominal rate; loop vars must not differ from $H/$J only by case).
$pairs = @()
foreach ($hr in $H) {
    $best = $null; $bd = [double]::MaxValue
    foreach ($jr in $J) {
        $d = [math]::Abs($jr.tick - $hr.tick)
        if ($d -lt $bd) { $bd = $d; $best = $jr }
    }
    if ($best -ne $null -and $bd -le 4000000) {  # 400 ms
        $dx = $best.mx - $hr.pwx
        $dz = $best.mz - $hr.pwz
        $mag = [math]::Sqrt($dx * $dx + $dz * $dz)
        # Signed error along the OWNER's own heading (his myrot, engine
        # convention (sin, cos)). Positive = we draw him AHEAD of where he
        # really is, i.e. the extrapolation overshot. Negative = we draw him
        # BEHIND, i.e. plain lag. The two have opposite fixes (lower vs raise
        # the dead-reckoning lead), so the unsigned magnitude alone cannot
        # tell us what to change.
        $th = $best.myrot * [math]::PI / 32768.0
        $along = $dx * [math]::Sin($th) + $dz * [math]::Cos($th)
        $pairs += [pscustomobject]@{
            ts       = $hr.ts
            dt_ms    = [int] ($bd / 10000)
            spd      = $hr.spd
            posErr   = [math]::Round($mag, 0)
            along    = [math]::Round($along, 0)
            distSeen = $hr.dist
            onframe  = $hr.onframe
            age      = $hr.age
        }
    }
}

"`npairs within 400 ms: {0}" -f $pairs.Count
if ($pairs.Count -eq 0) { exit 1 }
"posErr (puppet as drawn HERE vs its true position on the peer): mean {0:N0}  median {1}  p95 {2}  max {3}" -f `
    (($pairs.posErr | Measure-Object -Average).Average),
    (($pairs.posErr | Sort-Object)[[int]($pairs.Count / 2)]),
    (($pairs.posErr | Sort-Object)[[int]($pairs.Count * 0.95)]),
    (($pairs.posErr | Measure-Object -Maximum).Maximum)

# Lag or overshoot? Opposite fixes, so report the signed along-heading error.
$overshoot = @($pairs | Where-Object { $_.along -gt 10 }).Count
$lag = @($pairs | Where-Object { $_.along -lt -10 }).Count
"`nalong-heading error (>10 ahead = extrapolation overshoot, <-10 = lag): overshoot {0}  lag {1}  of {2}  (mean {3:N0})" -f `
    $overshoot, $lag, $pairs.Count, (($pairs.along | Measure-Object -Average).Average)

"`nposErr by own-kart speed (does the error grow with speed?):"
foreach ($b in @(@(0, 0.5), @(0.5, 2), @(2, 3.5), @(3.5, 99))) {
    $s = @($pairs | Where-Object { $_.spd -ge $b[0] -and $_.spd -lt $b[1] })
    if ($s.Count -gt 0) {
        "  spd {0}-{1}: n={2}  posErr mean {3:N0}  max {4}" -f $b[0], $b[1], $s.Count,
            (($s.posErr | Measure-Object -Average).Average), (($s.posErr | Measure-Object -Maximum).Maximum)
    }
}

"`nposErr by distance the driver sees (close passes are what the report is about):"
foreach ($b in @(@(0, 80), @(80, 160), @(160, 400), @(400, 100000))) {
    $s = @($pairs | Where-Object { $_.distSeen -ge $b[0] -and $_.distSeen -lt $b[1] })
    if ($s.Count -gt 0) {
        "  dist {0}-{1}: n={2}  posErr mean {3:N0}  max {4}  onframe {5}/{6}" -f $b[0], $b[1], $s.Count,
            (($s.posErr | Measure-Object -Average).Average), (($s.posErr | Measure-Object -Maximum).Maximum),
            (@($s | Where-Object { $_.onframe -eq 1 }).Count), $s.Count
    }
}

# DECISIVE test, high-speed only: is the error LAG (draw him behind, along his
# own heading) or corner-CUTTING (perpendicular, the extrapolation overshooting a
# turn)? Parked samples average both to ~0 and hide the signal, so restrict to
# spd >= 3.5. Mean along-heading ~= -mean posErr means pure lag (fix: raise the
# dead-reckoning lead). Mean near zero with large magnitude means perpendicular,
# i.e. the constant-velocity guess overshoots turns (fix: lower the lead, or
# project it onto the turn). Also report it as ms of travel so it can be compared
# with the ~33 ms snapshot interval.
$fast = @($pairs | Where-Object { $_.spd -ge 3.5 })
if ($fast.Count -gt 0) {
    $vms = ($fast.spd | Measure-Object -Average).Average * 60.0   # units per second
    "HIGH SPEED ONLY (spd>=3.5, n={0}): mean posErr {1:N0}  mean along-heading {2:N0}  |along|/posErr {3:N2}" -f `
        $fast.Count, (($fast.posErr | Measure-Object -Average).Average),
        (($fast.along | Measure-Object -Average).Average),
        (([math]::Abs(($fast.along | Measure-Object -Average).Average)) / [math]::Max(1, ($fast.posErr | Measure-Object -Average).Average))
    "  along-heading spread: mean {0:N0}  sd {1:N0}  (a signed mean near zero with this much spread = perpendicular error)" -f `
        (($fast.along | Measure-Object -Average).Average),
        ([math]::Sqrt(((($fast.along | ForEach-Object { [math]::Pow($_ - ($fast.along | Measure-Object -Average).Average, 2) }) | Measure-Object -Sum).Sum) / $fast.Count))
    "  mean posErr expressed as time of travel at the mean speed ({0:N0} units/s): {1:N0} ms  vs a ~33 ms snapshot interval" -f `
        $vms, ((($fast.posErr | Measure-Object -Average).Average) / $vms * 1000.0)
}

# Confirm corner-cutting WITHOUT another LAN run: if the error is the constant-
# velocity lead overshooting a turn, it must concentrate where the owner was
# actually turning. Turn rate comes from consecutive rows of the OWNER's own log
# (his myrot over his own timestamps), so it needs no angle convention shared
# between the machines - only that rot is a turn angle, and |delta| is taken so
# the sign/negation question cannot matter.
function Turn-Rate([array] $rows) {
    $map = @{}
    for ($i = 1; $i -lt $rows.Count; $i++) {
        $dt = ($rows[$i].tick - $rows[$i - 1].tick) / 10000.0   # ms
        if ($dt -le 0 -or $dt -gt 500) { continue }
        $d = [math]::Abs(($rows[$i].myrot - $rows[$i - 1].myrot + 32768 + 65536) % 65536 - 32768)
        # deg/sec, treating rot as a 16-bit turn angle (65536 = full circle)
        $map[$rows[$i].tick] = ($d / 65536.0) * 360.0 / ($dt / 1000.0)
    }
    return $map
}
$turnJ = Turn-Rate $J
foreach ($p in $pairs) {
    $tTick = ($J | Where-Object { [math]::Abs($_.tick - $p.tick) -le 4000000 } |
        Sort-Object { [math]::Abs($_.tick - $p.tick) } | Select-Object -First 1)
    if ($tTick -ne $null -and $turnJ.ContainsKey($tTick.tick)) { $p | Add-Member -NotePropertyName turn -NotePropertyValue $turnJ[$tTick.tick] }
    else { $p | Add-Member -NotePropertyName turn -NotePropertyValue 0.0 }
}
"`nposErr by the OWNER's turn rate (corner-cutting shows up as error only while turning):"
foreach ($b in @(@(0, 20), @(20, 60), @(60, 150), @(150, 100000))) {
    $s = @($pairs | Where-Object { $_.spd -ge 2 -and $_.turn -ge $b[0] -and $_.turn -lt $b[1] })
    if ($s.Count -gt 0) {
        "  turn {0,3}-{1,5} deg/s at spd>=2: n={2,3}  posErr mean {3:N0}  max {4}" -f $b[0], $b[1], $s.Count,
            (($s.posErr | Measure-Object -Average).Average), (($s.posErr | Measure-Object -Maximum).Maximum)
    }
}

"--- worst {0} samples: close, fast, and badly placed ---" -f $TopN
$pairs | Sort-Object posErr -Descending | Select-Object -First $TopN ts, spd, distSeen, posErr, along, age, onframe |
    Format-Table -AutoSize | Out-String -Width 140
