<#
.SYNOPSIS
    Writes dist\SHA256SUMS.txt for every .exe and .zip release file.
    Run this LAST, after all signing, because signing changes file hashes.
#>
param([string]$Dist = (Join-Path $PSScriptRoot "..\dist"))

$ErrorActionPreference = "Stop"
$files = Get-ChildItem -Path $Dist -File | Where-Object { $_.Extension -in ".exe", ".zip" } | Sort-Object Name
if (-not $files) { throw "No release files found in $Dist" }

# Uses .NET directly so it works in both Windows PowerShell 5.1 and PowerShell 7
$sha = [System.Security.Cryptography.SHA256]::Create()
$lines = foreach ($f in $files) {
    $stream = [System.IO.File]::OpenRead($f.FullName)
    try { $hex = -join ($sha.ComputeHash($stream) | ForEach-Object { $_.ToString("x2") }) }
    finally { $stream.Dispose() }
    "{0}  {1}" -f $hex, $f.Name
}
[System.IO.File]::WriteAllLines((Join-Path (Resolve-Path $Dist) "SHA256SUMS.txt"), $lines)
$lines
