# Cross-tabulates the render-decision signals in one PuppetDbg log.
#
# queued= is USELESS and this script proves why: gPlayersToRenderCount is reset
# to 0 at render_player.c:349 and :389, so the load list only exists inside the
# render pass. Reading it from the logic thread always sees 0 - do not interpret
# it. What IS trustworthy with gNoCulling off (cull=0) is `draw`, the bit the
# render pass latched itself, plus `incone` (the probe's own recomputation of the
# same gate) and `onframe` (whether the kart projects inside the visible frame).
param([string] $Log = 'C:\temp\sk-host\logs\Spaghetti Kart.log', [string] $Label = 'host')

$Rx = 'onframe=(?<onf>\d+).*?err=\s*(?<err>\d+) age=\s*(?<age>\d+)ms draw=(?<draw>\d) ' +
      'incone=(?<inc>\d) rad=(?<rad>-?\d+) spd=\s*(?<spd>[\d.]+) fov=\s*(?<fov>\d+)'

$rows = @()
foreach ($x in (Select-String -Path $Log -Pattern 'PuppetDbg' | ForEach-Object { $_.Line })) {
    if ($x -match $Rx) {
        $g = $Matches
        $rows += [pscustomobject]@{
            onf  = [int] $g.onf
            err  = [int] $g.err
            age  = [int] $g.age
            draw = [int] $g.draw
            inc  = [int] $g.inc
            spd  = [double] $g.spd
        }
    }
}
"=== {0}: {1} rows ===" -f $Label, $rows.Count
if ($rows.Count -eq 0) { exit 1 }

"`ndraw bit distribution : {0}" -f ((($rows | Group-Object draw | ForEach-Object { "$($_.Name) x$($_.Count)" }) -join ', '))

"`nDoes the probe's own cone recomputation agree with the engine's latched bit?"
$rows | Group-Object inc, draw | ForEach-Object { "  incone,draw = {0} : {1}" -f $_.Name, $_.Count }

"`nEngine draw decision vs whether the kart projects inside the visible frame:"
$rows | Group-Object draw, onf | ForEach-Object { "  draw,onframe = {0} : {1}" -f $_.Name, $_.Count }

$onScreen = @($rows | Where-Object { $_.onf -eq 1 })
$hiddenOnScreen = @($onScreen | Where-Object { $_.draw -eq 0 })
"`nTHE CASE THAT MATTERS: kart is inside the visible frame but the engine will not draw it"
"  {0} of {1} on-screen samples ({2:P0})" -f $hiddenOnScreen.Count, $onScreen.Count,
    ($hiddenOnScreen.Count / [math]::Max(1, $onScreen.Count))

"`nSame split by speed (is it a high-speed phenomenon?)"
foreach ($b in @(@(0, 0.5), @(0.5, 2), @(2, 3.5), @(3.5, 99))) {
    $s = @($onScreen | Where-Object { $_.spd -ge $b[0] -and $_.spd -lt $b[1] })
    if ($s.Count -gt 0) {
        $h = @($s | Where-Object { $_.draw -eq 0 }).Count
        "  spd {0}-{1}: {2} of {3} on-screen samples undrawn" -f $b[0], $b[1], $h, $s.Count
    }
}

# Runs on a build before draw was meaningful (gNoCulling on) are excluded by the
# caller passing the right log; guard so a bad log cannot mislead.
if ((@($rows | Where-Object { $_.draw -eq 0 }).Count) -eq 0) {
    "`nWARNING: draw is 1 on every row - this log was taken with gNoCulling ON,"
    "so the draw bit is forced and this whole analysis is meaningless for it."
}
