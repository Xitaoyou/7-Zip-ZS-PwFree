<#
.SYNOPSIS
  Builds and signs the Win11 sparse MSIX used for the modern top-level context
  menu.

.DESCRIPTION
  The package is signed with a throwaway self-signed certificate. That key is
  local-only and re-generated on every run, so the PFX password is never a
  secret worth persisting: it is generated per invocation unless the caller
  passes -CertPassword explicitly, which keeps the script usable in CI without
  a credential, and stops the private key of the shipped package from being
  exportable by anyone who can read this repository (it used to be hardcoded).

.PARAMETER Optional
  Return success without producing a package when the Windows SDK tooling is
  absent. Without it a missing makeappx/signtool is a hard failure, because a
  build that silently ships no context-menu package is worse than a red build.
#>
param(
  [string]$OutDir = ".",
  [string]$CertPassword = "",
  [switch]$Optional
)

$ErrorActionPreference = "Stop"

$repoRoot = Split-Path -Parent $PSScriptRoot
$manifestSrc = Join-Path $repoRoot "CPP\7zip\UI\Explorer\Win11Sparse\AppxManifest.xml"
$logoSrc = Join-Path $repoRoot "DOC\unlockzip-icon.png"

$sdkBin = "C:\Program Files (x86)\Windows Kits\10\bin"
$makeappx = $null
$signtool = $null
if (Test-Path $sdkBin) {
  $makeappx = Get-ChildItem $sdkBin -Recurse -Filter "makeappx.exe" -ErrorAction SilentlyContinue |
    Where-Object { $_.FullName -match "\\x64\\" } | Sort-Object FullName -Descending | Select-Object -First 1 -ExpandProperty FullName
  $signtool = Get-ChildItem $sdkBin -Recurse -Filter "signtool.exe" -ErrorAction SilentlyContinue |
    Where-Object { $_.FullName -match "\\x64\\" } | Sort-Object FullName -Descending | Select-Object -First 1 -ExpandProperty FullName
}

if (-not $makeappx -or -not $signtool) {
  $msg = "Windows SDK makeappx.exe or signtool.exe not found under $sdkBin."
  if ($Optional) {
    Write-Warning "$msg Skipping the Win11 Sparse MSIX build (allowed by -Optional)."
    exit 0
  }
  Write-Error "$msg Install the Windows SDK (App Certification Kit) or pass -Optional to skip."
  exit 1
}

foreach ($required in @($manifestSrc, $logoSrc)) {
  if (-not (Test-Path $required)) {
    Write-Error "Required input missing: $required"
    exit 1
  }
}

# Per-run password: the PFX is deleted again at the end, so there is nothing to
# remember. Callers that need a fixed password (rare) can pass -CertPassword.
$generatedPassword = $false
if (-not $CertPassword) {
  $bytes = [byte[]]::new(24)
  $rng = [System.Security.Cryptography.RandomNumberGenerator]::Create()
  $rng.GetBytes($bytes)
  $rng.Dispose()
  $CertPassword = [Convert]::ToBase64String($bytes)
  $generatedPassword = $true
}

$stage = Join-Path $env:TEMP ("uz_sparse_" + [guid]::NewGuid().ToString("N"))
$assetsDir = Join-Path $stage "Assets"
New-Item -ItemType Directory -Force -Path $assetsDir, $OutDir | Out-Null

$msixPath = Join-Path $OutDir "UnlockZipSparse.msix"
$cerPath  = Join-Path $OutDir "UnlockZip.cer"
$pfxPath  = Join-Path $stage "UnlockZip.pfx"
$certThumbprint = ""

try {
  Copy-Item $manifestSrc (Join-Path $stage "AppxManifest.xml") -Force
  Copy-Item $logoSrc (Join-Path $assetsDir "StoreLogo.png") -Force

  & $makeappx pack /d $stage /p $msixPath /nv /o | Out-Null
  if ($LASTEXITCODE -ne 0) { throw "makeappx pack failed with exit code $LASTEXITCODE" }

  # Ephemeral self-signed code-signing certificate for CN=UnlockZip.
  $cert = New-SelfSignedCertificate -Type Custom -Subject "CN=UnlockZip" `
    -KeyUsage DigitalSignature -FriendlyName "UnlockZip Win11 Context Menu" `
    -CertStoreLocation "Cert:\CurrentUser\My" `
    -TextExtension @("2.5.29.37={text}1.3.6.1.5.5.7.3.3", "2.5.29.19={text}") `
    -NotAfter (Get-Date).AddYears(10)
  $certThumbprint = $cert.Thumbprint

  $securePwd = ConvertTo-SecureString -String $CertPassword -Force -AsPlainText
  Export-PfxCertificate -Cert $cert -FilePath $pfxPath -Password $securePwd | Out-Null
  Export-Certificate -Cert $cert -FilePath $cerPath | Out-Null

  & $signtool sign /fd SHA256 /a /f $pfxPath /p $CertPassword $msixPath | Out-Null
  if ($LASTEXITCODE -ne 0) { throw "signtool sign failed with exit code $LASTEXITCODE" }
} finally {
  # Never leave the exported private key behind.
  if ($pfxPath -and (Test-Path $pfxPath)) { Remove-Item $pfxPath -Force -ErrorAction SilentlyContinue }
  if ($certThumbprint) {
    Remove-Item ("Cert:\CurrentUser\My\" + $certThumbprint) -Force -ErrorAction SilentlyContinue
  }
  Remove-Item $stage -Recurse -Force -ErrorAction SilentlyContinue
  if ($generatedPassword) { $CertPassword = "" }
}

if (-not (Test-Path $msixPath)) {
  Write-Error "the sparse package was not produced at $msixPath"
  exit 1
}
Write-Host "Built & signed Win11 Sparse Package: $msixPath + $cerPath"
