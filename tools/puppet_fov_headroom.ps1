# What could a wider field of view actually recover?
#
# of the samples where the puppet was NOT inside the visible frame, how far off
# the camera heading was it? A kart slightly outside the frame edge is recoverable
# by widening the FOV; one that is beside or behind the driver is not reachable by
# any sane FOV (it needs >180 deg horizontal). This sizes the fix before writing it.
param(
    [string] $HostLog = 'C:\temp\sk-host\logs\Spaghetti Kart.log',
    [string] $JoinLog = 'C:\temp\sk-join\logs\Spaghetti Kart.log'
)
$Rx = 'fwd=\s*(?<fwd>[+-]?\d+) lat=\s*(?<lat>[+-]?\d+) dist=\s*(?<dist>\d+) ang=\s*(?<ang>[+-]?[\d.]+) ' +
      '.*?onframe=(?<onf>\d+).*?fov=\s*(?<fov>\d+) asp=\s*(?<asp>[\d.]+)'

foreach ($f in @($HostLog, $JoinLog)) {
    $rows = @()
    foreach ($x in (Select-String -Path $f -Pattern 'PuppetDbg' | ForEach-Object { $_.Line })) {
        if ($x -match $Rx) {
            $rows += [pscustomobject]@{
                fwd = [int] $Matches.fwd; lat = [int] $Matches.lat
                dist = [int] $Matches.dist; ang = [math]::Abs([double] $Matches.ang)
                onf = [int] $Matches.onf
            }
        }
    }
    if ($rows.Count -eq 0) { continue }
    $off = @($rows | Where-Object { $_.onf -eq 0 })
    "`n=== {0} : {1} samples, {2} off-frame ({3:P0}) ===" -f (Split-Path (Split-Path (Split-Path $f)) -Leaf),
        $rows.Count, $off.Count, ($off.Count / $rows.Count)

    "  off-frame by |angle| off the camera heading:"
    foreach ($b in @(@(0, 30), @(30, 45), @(45, 60), @(60, 90), @(90, 120), @(120, 181))) {
        $s = @($off | Where-Object { $_.ang -ge $b[0] -and $_.ang -lt $b[1] })
        if ($s.Count -gt 0) {
            "    {0,3}-{1,3} deg : {2,4}  (median dist {3})" -f $b[0], $b[1], $s.Count,
                (($s.dist | Sort-Object)[[int]($s.Count / 2)])
        }
    }
    # Behind the camera (fwd <= 0) can never be framed by a chase camera.
    $behind = @($off | Where-Object { $_.fwd -le 0 })
    "  behind the camera (fwd<=0, unrecoverable by FOV) : {0} of {1} off-frame ({2:P0})" -f `
        $behind.Count, $off.Count, ($behind.Count / [math]::Max(1, $off.Count))

    # How wide would the horizontal FOV have to be to include each off-frame kart,
    # given it is in front? horizontal half-angle = atan(|lat|/fwd).
    $need = @($off | Where-Object { $_.fwd -gt 0 } | ForEach-Object { [math]::Atan([math]::Abs($_.lat) / $_.fwd) * 180 / [math]::PI })
    if ($need.Count -gt 0) {
        $sorted = $need | Sort-Object
        "  required HORIZONTAL half-angle for the in-front off-frame cases:"
        "    median {0:N0} deg   p75 {1:N0}   p90 {2:N0}   max {3:N0}" -f `
            $sorted[[int]($sorted.Count / 2)], $sorted[[int]($sorted.Count * 0.75)],
            $sorted[[int]($sorted.Count * 0.9)], (($need | Measure-Object -Maximum).Maximum)
        "    current horizontal half-angle at fov=40, 4:3  = 26 deg (atan(tan(20)*1.333))"
        "    reachable at fov=60, 4:3 = 37 deg;  fov=80 = 49 deg"
        foreach ($cap in @(37, 49, 60)) {
            $n = @($need | Where-Object { $_ -le $cap }).Count
            "    widening to {0} deg horizontal would recover {1} of {2} off-frame samples ({3:P0} of all off-frame)" -f `
                $cap, $n, $off.Count, ($n / [math]::Max(1, $off.Count))
        }
    }
}
