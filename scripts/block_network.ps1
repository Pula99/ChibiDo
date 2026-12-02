<#
.SYNOPSIS
    Optional Windows Firewall defense-in-depth hardening for ChibiDo.
.DESCRIPTION
    ChibiDo compiles with zero network libraries (no Winsock, WinHTTP, or WinINet).
    This script adds an explicit OS-level outbound block rule for ChibiDo.exe.
    Requires an elevated (Administrator) PowerShell session.
#>
param(
    [string]$ExePath = (Join-Path $PSScriptRoot "ChibiDo.exe")
)

if (-not (Test-Path $ExePath)) {
    $ExePath = Join-Path $PSScriptRoot "..\build\ChibiDo.exe"
}

$resolved = (Resolve-Path $ExePath -ErrorAction Stop).Path
$ruleName = "ChibiDo_StrictOffline_OutboundBlock"

Remove-NetFirewallRule -DisplayName $ruleName -ErrorAction SilentlyContinue
New-NetFirewallRule `
    -DisplayName $ruleName `
    -Direction Outbound `
    -Program $resolved `
    -Action Block `
    -Profile Any `
    -Description "Defense-in-depth outbound block for strictly offline ChibiDo widget." | Out-Null

Write-Host "[OK] Added Windows Firewall outbound block rule '$ruleName' for:" -ForegroundColor Green
Write-Host "     $resolved"
