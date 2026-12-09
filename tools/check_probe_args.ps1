# Guards the bug I just shipped-and-fixed: a format string gained two specifiers while its
# argument list did not, which silently shifts every later field and is undefined behaviour.
# C++ does not check snprintf pairs, so the build stayed green. Count them instead.
#
# Usage: powershell -File tools\check_probe_args.ps1 [src\engine\network\NetPuppet.cpp]
param([string]$Path = 'src\engine\network\NetPuppet.cpp')
$ErrorActionPreference = 'Stop'
$text = [IO.File]::ReadAllText((Resolve-Path $Path))

$bad = 0
foreach ($m in [regex]::Matches($text, 'snprintf\(\s*(\w+)\s*,\s*sizeof\([^)]*\)\s*,(.*?)\);', 'Singleline')) {
    $body = $m.Groups[2].Value
    # Split off the format string (a run of adjacent string literals) from the arguments.
    $litMatches = [regex]::Matches($body, '^\s*(?:"(?:[^"\\]|\\.)*"\s*)+', 'Singleline')
    if ($litMatches.Count -eq 0) { continue }
    $lit = $litMatches[0].Value
    $args = $body.Substring($lit.Length)
    if (-not $args.StartsWith(',')) { continue }
    $args = $args.Substring(1)

    $specs = [regex]::Matches($lit, '%[-+ #0]*[0-9]*(?:\.[0-9]+)?(?:ll|l|h)?[diouxXeEfgGaAcspn%]')
    $nFmt = 0
    foreach ($s in $specs) { if ($s.Value -ne '%%') { $nFmt++ } }

    # Top-level commas in the argument list. Member access is stripped first: 'pl->pos[0]'
    # contains '>', which naively counted as a closing bracket, drove the depth negative and
    # hid every later comma - a false FAIL on correct code. Templates are rare enough in a
    # vararg list that tracking parens alone is the honest choice.
    $args = $args -replace '->', '.'
    $args = [regex]::Replace($args, '"(?:[^"\\]|\\.)*"', '""')
    $depth = 0; $nArg = 0
    for ($i = 0; $i -lt $args.Length; $i++) {
        $c = $args[$i]
        if ($c -eq '(') { $depth++ }
        elseif ($c -eq ')') { $depth-- }
        elseif ($c -eq ',' -and $depth -eq 0) { $nArg++ }
    }
    if ($args.Trim().Length -gt 0) { $nArg++ }   # last argument has no trailing comma

    $tag = ($lit -split '\\n')[0]
    $tag = (($tag -replace '^\s*"') -replace '"$')
    if ($tag.Length -gt 46) { $tag = $tag.Substring(0, 46) }
    $ok = if ($nFmt -eq $nArg) { 'OK  ' } else { 'BAD ' }
    if ($nFmt -ne $nArg) { $bad++ }
    Write-Host ("   {0} specifiers={1,3}  arguments={2,3}   {3}" -f $ok, $nFmt, $nArg, $tag)
}
Write-Host ''
if ($bad -gt 0) { Write-Host "FAIL: $bad snprintf call(s) with mismatched format/argument counts"; exit 1 }
Write-Host 'OK: every snprintf in this file has matching format and argument counts'
