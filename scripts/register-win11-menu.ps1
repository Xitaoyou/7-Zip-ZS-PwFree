param(
  [switch]$Register,
  [switch]$Unregister,
  [string]$InstallDir = ""
)
$ErrorActionPreference = "Stop"
if (-not $InstallDir) { $InstallDir = $PSScriptRoot }

if ($Unregister) {
  Get-AppxPackage -Name "UnlockZip.ShellExt" -ErrorAction SilentlyContinue | Remove-AppxPackage -ErrorAction SilentlyContinue
  Write-Host "Unregistered UnlockZip Win11 modern context menu."
  exit 0
}

if ($Register) {
  $msix = Join-Path $InstallDir "UnlockZipSparse.msix"
  $cer  = Join-Path $InstallDir "UnlockZip.cer"
  if (-not (Test-Path $msix) -or -not (Test-Path $cer)) {
    throw "Missing UnlockZipSparse.msix or UnlockZip.cer in $InstallDir"
  }
  Import-Certificate -FilePath $cer -CertStoreLocation "Cert:\LocalMachine\Root" | Out-Null
  Import-Certificate -FilePath $cer -CertStoreLocation "Cert:\LocalMachine\TrustedPeople" | Out-Null
  Get-AppxPackage -Name "UnlockZip.ShellExt" -ErrorAction SilentlyContinue | Remove-AppxPackage -ErrorAction SilentlyContinue
  Add-AppxPackage -Path $msix -ExternalLocation $InstallDir
  Write-Host "Registered UnlockZip Win11 modern context menu!"
}
