<#
.SYNOPSIS
    Configures Ed25519 public/private key SSH authentication from Windows to a Linux host.

.EXAMPLE
    powershell -ExecutionPolicy Bypass -File scripts\setup_ssh_key_auth.ps1 -RemoteUser root
    powershell -ExecutionPolicy Bypass -File scripts\setup_ssh_key_auth.ps1 -RemoteHost 192.168.1.40 -RemoteUser zero
#>
[CmdletBinding()]
param(
    [string]$RemoteHost = "192.168.1.40",

    [Parameter(Mandatory = $true)]
    [string]$RemoteUser,

    [int]$Port = 22,

    [string]$KeyPath = "$env:USERPROFILE\.ssh\id_ed25519"
)

Set-StrictMode -Version Latest
$ErrorActionPreference = "Stop"

$sshDir = Split-Path -Parent $KeyPath
$pubKeyPath = "$KeyPath.pub"

# 1. Reuse existing Ed25519 keypair, or generate one if missing
if (-not (Test-Path -LiteralPath $pubKeyPath)) {
    New-Item -ItemType Directory -Force -Path $sshDir | Out-Null
    Write-Host "Generating Ed25519 keypair at $KeyPath ..."
    & ssh-keygen -t ed25519 -f $KeyPath -N '""'
    if ($LASTEXITCODE -ne 0) {
        throw "ssh-keygen failed with exit code $LASTEXITCODE"
    }
} else {
    Write-Host "Using existing public key: $pubKeyPath"
}

# 2. Idempotently install public key on the remote Linux host (prompts for password once)
$pubKey = (Get-Content -Raw -LiteralPath $pubKeyPath).Trim()
if ([string]::IsNullOrWhiteSpace($pubKey)) {
    throw "Public key file '$pubKeyPath' is empty."
}
$pubKeyB64 = [Convert]::ToBase64String([System.Text.Encoding]::ASCII.GetBytes($pubKey))

# Pipe the script via stdin to 'tr -d "\r" | sh -s' so Windows PowerShell 5.1 never strips quotes from SSH argv
$remoteScript = @"
set -e
umask 077
mkdir -p ~/.ssh
touch ~/.ssh/authorized_keys
key=`$(printf '%s' '$pubKeyB64' | base64 -d)
grep -qxF "`$key" ~/.ssh/authorized_keys || printf '%s\n' "`$key" >> ~/.ssh/authorized_keys
chmod 700 ~/.ssh
chmod 600 ~/.ssh/authorized_keys
command -v restorecon >/dev/null 2>&1 && restorecon -R ~/.ssh || true
"@ -replace "`r`n", "`n"

Write-Host "Installing public key on $RemoteUser@${RemoteHost}:$Port ..."
$remoteScript | & ssh -p $Port -o StrictHostKeyChecking=accept-new "$RemoteUser@$RemoteHost" "tr -d '\r' | sh -s"
if ($LASTEXITCODE -ne 0) {
    throw "Failed to install public key on $RemoteUser@$RemoteHost (exit code $LASTEXITCODE)"
}

# 3. Add Host entry to Windows ~/.ssh/config if not already present
$sshConfigDir = "$env:USERPROFILE\.ssh"
New-Item -ItemType Directory -Force -Path $sshConfigDir | Out-Null
$sshConfig = Join-Path $sshConfigDir "config"
$hostRegex = "(?m)^Host\s+$([regex]::Escape($RemoteHost))(?:\s|$)"

if (-not (Test-Path -LiteralPath $sshConfig) -or -not (Select-String -Path $sshConfig -Pattern $hostRegex -Quiet)) {
    $identityDisplay = $KeyPath -replace '\\', '/'
    $configEntry = @"

Host $RemoteHost
    HostName $RemoteHost
    User $RemoteUser
    Port $Port
    IdentityFile $identityDisplay
    IdentitiesOnly yes
"@
    Add-Content -Path $sshConfig -Value $configEntry -Encoding Ascii
    Write-Host "Added Host '$RemoteHost' to $sshConfig"
} else {
    Write-Host "Host '$RemoteHost' already present in $sshConfig"
}

# 4. Verify passwordless key-based authentication
Write-Host "Verifying passwordless SSH login to $RemoteHost ..."
& ssh -p $Port -o BatchMode=yes "$RemoteHost" "hostname && whoami && echo 'SSH key auth OK'"
if ($LASTEXITCODE -ne 0) {
    throw "BatchMode SSH verification to $RemoteHost failed (exit code $LASTEXITCODE)"
}

Write-Host "Done. Connect anytime with: ssh $RemoteHost"
