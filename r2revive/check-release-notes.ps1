# Checks r2revive\release-notes.json, the release notes the game shows from its main menu, against the rules the
# game and the release steps rely on. Run by .github/workflows/release-notes.yml before it publishes the file, by
# release-client.yml before a client release, and by revive-gameserver's scripts\push-gameserver-image.ps1 before
# a server release. Run it yourself after editing the notes:
#
#   powershell -File r2revive\check-release-notes.ps1
#
# Rules:
#   - Every entry has kind ("client" or "server"), version (1.2.3), date (2026-12-07) and one or more lines.
#   - Newest first: dates never go up from one entry to the next, and each kind's versions go down.
#   - Lines are plain ASCII text, at most 300 characters, without % or ` (the game's text boxes read both as
#     formatting codes). At most 30 lines per release.
#   - The current versions have a note: client-version.txt as a client entry, server-version.txt as a server
#     entry. So a release cannot go out without its note.
#
# Works in Windows PowerShell 5.1 and PowerShell 7 (the GitHub runners). Exit code 1 when a rule is broken.
param(
    [string]$Path = (Join-Path $PSScriptRoot 'release-notes.json'),
    [string]$ClientVersionFile = (Join-Path $PSScriptRoot 'client-version.txt'),
    [string]$ServerVersionFile = (Join-Path $PSScriptRoot 'server-version.txt')
)
$ErrorActionPreference = 'Stop'

$maxBytes = 100KB
$maxLines = 30
$maxLineLength = 300
$versionPattern = '^\d+\.\d+\.\d+$'

$problems = New-Object System.Collections.Generic.List[string]

function Read-Version([string]$File, [string]$What) {
    if (-not (Test-Path -LiteralPath $File)) { $problems.Add("$File is missing."); return $null }
    $value = ([string](Get-Content -LiteralPath $File -Raw)).Trim()
    if ($value -notmatch $versionPattern) { $problems.Add("$File holds '$value', not a $What version like 1.2.3."); return $null }
    return $value
}

$clientVersion = Read-Version $ClientVersionFile 'client'
$serverVersion = Read-Version $ServerVersionFile 'server'

if (-not (Test-Path -LiteralPath $Path)) {
    Write-Host "ERROR: $Path is missing."
    exit 1
}
if ((Get-Item -LiteralPath $Path).Length -gt $maxBytes) { $problems.Add("The file is larger than $($maxBytes / 1KB) KB.") }

try {
    $root = Get-Content -LiteralPath $Path -Raw -Encoding UTF8 | ConvertFrom-Json
} catch {
    Write-Host "ERROR: $Path is not valid JSON: $($_.Exception.Message)"
    exit 1
}

$notes = @($root.notes)
if ($null -eq $root.notes -or $notes.Count -eq 0) { $problems.Add('The file has no "notes" list, or the list is empty.') }

$seen = @{}
$lastVersion = @{}
$lastDate = $null
$index = 0
foreach ($note in $notes) {
    $index++
    $kind = [string]$note.kind
    $version = [string]$note.version
    # PowerShell 7 may hand a date-like string back as a DateTime.
    $date = if ($note.date -is [datetime]) { $note.date.ToString('yyyy-MM-dd') } else { [string]$note.date }
    $name = "Entry $index ($kind $version)"

    if ($kind -cne 'client' -and $kind -cne 'server') { $problems.Add("$name`: kind must be `"client`" or `"server`".") }
    if ($version -notmatch $versionPattern) { $problems.Add("$name`: version must look like 1.2.3.") }

    $parsedDate = [datetime]::MinValue
    $dateOk = $date -match '^\d{4}-\d{2}-\d{2}$' -and
        [datetime]::TryParseExact($date, 'yyyy-MM-dd', [cultureinfo]::InvariantCulture, [System.Globalization.DateTimeStyles]::None, [ref]$parsedDate)
    if (-not $dateOk) {
        $problems.Add("$name`: date must be a real date like 2026-12-07.")
    } else {
        if ($null -ne $lastDate -and $parsedDate -gt $lastDate) { $problems.Add("$name`: its date is later than the entry above it. Newest goes first.") }
        $lastDate = $parsedDate
    }

    if ($version -match $versionPattern -and ($kind -ceq 'client' -or $kind -ceq 'server')) {
        $key = "$kind $version"
        if ($seen.ContainsKey($key)) { $problems.Add("$name`: there are two entries for $key.") }
        $seen[$key] = $true
        $parsed = [version]$version
        if ($lastVersion.ContainsKey($kind) -and $parsed -ge $lastVersion[$kind]) {
            $problems.Add("$name`: $kind versions must go down from the top; it comes after $kind $($lastVersion[$kind]).")
        }
        $lastVersion[$kind] = $parsed
    }

    $lines = @($note.lines)
    if ($null -eq $note.lines -or $lines.Count -eq 0) { $problems.Add("$name`: it has no lines.") }
    if ($lines.Count -gt $maxLines) { $problems.Add("$name`: more than $maxLines lines.") }
    $lineNumber = 0
    foreach ($line in $lines) {
        $lineNumber++
        if ($line -isnot [string] -or $line.Trim() -eq '') { $problems.Add("$name, line $lineNumber`: every line must be text."); continue }
        if ($line.Length -gt $maxLineLength) { $problems.Add("$name, line $lineNumber`: longer than $maxLineLength characters.") }
        if ($line -match '[%`]') { $problems.Add("$name, line $lineNumber`: the percent sign and the backtick are not allowed (write `"percent`").") }
        if ($line -cmatch '[^\x20-\x7E]') { $problems.Add("$name, line $lineNumber`: only plain ASCII characters (no curly quotes, long dashes, accents or line breaks).") }
    }
}

if ($clientVersion -and -not $seen.ContainsKey("client $clientVersion")) {
    $problems.Add("No entry for client $clientVersion (client-version.txt). Add its note.")
}
if ($serverVersion -and -not $seen.ContainsKey("server $serverVersion")) {
    $problems.Add("No entry for server $serverVersion (server-version.txt). Add its note.")
}

if ($problems.Count -gt 0) {
    Write-Host "release-notes.json has $($problems.Count) problem(s):"
    foreach ($problem in $problems) { Write-Host "  - $problem" }
    exit 1
}

Write-Host "release-notes.json is fine: $($notes.Count) releases; client $clientVersion and server $serverVersion have their notes."
exit 0
