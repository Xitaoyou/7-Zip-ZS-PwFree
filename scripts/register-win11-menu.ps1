param(
  [switch]$Register,
  [switch]$Unregister,
  [string]$InstallDir = ""
)
$ErrorActionPreference = "Stop"

$PkgName = "UnlockZip.ShellExt"
# The self-signed certificate is what makes the sparse package installable, so
# it has to be removed together with the package -- otherwise uninstalling left
# two trusted root/trusted-people entries behind forever.
$CertSubject = "CN=UnlockZip"

if (-not $InstallDir) { $InstallDir = $PSScriptRoot }

function Remove-UnlockZipCertificates {
  $removed = 0
  foreach ($store in @("Cert:\LocalMachine\Root", "Cert:\LocalMachine\TrustedPeople")) {
    $certs = Get-ChildItem -Path $store -ErrorAction SilentlyContinue |
      Where-Object { $_.Subject -eq $CertSubject }
    foreach ($c in $certs) {
      try {
        Remove-Item -Path $c.PSPath -Force -ErrorAction Stop
        $removed++
        Write-Host ("Removed certificate {0} from {1}" -f $c.Thumbprint, $store)
      } catch {
        Write-Warning ("Could not remove certificate {0} from {1}: {2}" -f $c.Thumbprint, $store, $_.Exception.Message)
      }
    }
  }
  if ($removed -eq 0) { Write-Host "No UnlockZip certificate was present in the machine stores." }
}

if ($Unregister) {
  $pkgs = @(Get-AppxPackage -Name $PkgName -ErrorAction SilentlyContinue)
  if ($pkgs.Count -gt 0) {
    $pkgs | Remove-AppxPackage -ErrorAction SilentlyContinue
    Write-Host "Removed the UnlockZip Win11 sparse package."
  } else {
    Write-Host "The UnlockZip Win11 sparse package was not installed."
  }
  Remove-UnlockZipCertificates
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

  # Add the new package alongside the old one first. Remove-AppxPackage used to
  # run before Add-AppxPackage, so a broken new package left the user with no
  # context menu at all and no way to get the previous one back.
  $existing = @(Get-AppxPackage -Name $PkgName -ErrorAction SilentlyContinue)
  try {
    Add-AppxPackage -Path $msix -ExternalLocation $InstallDir -ErrorAction Stop
  } catch {
    if ($existing.Count -eq 0) {
      # Nothing was there before, so there is nothing to protect: drop the
      # certificates we just trusted to leave the machine as we found it.
      Remove-UnlockZipCertificates
    }
    throw
  }

  # Only remove registrations for other versions; the freshly installed package
  # must survive, so compare by package full name and skip the new one.
  $new = @(Get-AppxPackage -Name $PkgName -ErrorAction SilentlyContinue)
  $newNames = @($new | ForEach-Object { $_.PackageFullName })
  foreach ($old in $existing) {
    if ($newNames -contains $old.PackageFullName) { continue }
    try {
      Remove-AppxPackage -Package $old.PackageFullName -ErrorAction Stop
    } catch {
      Write-Warning ("Could not remove the previous package {0}: {1}" -f $old.PackageFullName, $_.Exception.Message)
    }
  }

  if ($new.Count -eq 0) { throw "Add-AppxPackage reported success but the package is not registered." }
  Write-Host "Registered UnlockZip Win11 modern context menu!"
  exit 0
}

Write-Host "Usage: register-win11-menu.ps1 -Register | -Unregister [-InstallDir <path>]"
