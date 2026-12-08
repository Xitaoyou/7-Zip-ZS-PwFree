param(
  [string]$OutDir = "."
)
$ErrorActionPreference = "Stop"

$repoRoot = Split-Path -Parent $PSScriptRoot
$manifestSrc = Join-Path $repoRoot "CPP\7zip\UI\Explorer\Win11Sparse\AppxManifest.xml"
$logoSrc = Join-Path $repoRoot "DOC\unlockzip-icon.png"

$makeappx = Get-ChildItem "C:\Program Files (x86)\Windows Kits\10\bin" -Recurse -Filter "makeappx.exe" -ErrorAction SilentlyContinue |
  Where-Object { $_.FullName -match "\\x64\\" } | Sort-Object FullName -Descending | Select-Object -First 1 -ExpandProperty FullName
$signtool = Get-ChildItem "C:\Program Files (x86)\Windows Kits\10\bin" -Recurse -Filter "signtool.exe" -ErrorAction SilentlyContinue |
  Where-Object { $_.FullName -match "\\x64\\" } | Sort-Object FullName -Descending | Select-Object -First 1 -ExpandProperty FullName

if (-not $makeappx -or -not $signtool) {
  Write-Warning "Windows SDK makeappx.exe or signtool.exe not found; skipping Win11 Sparse MSIX build."
  exit 0
}

$stage = Join-Path $env:TEMP ("uz_sparse_" + [guid]::NewGuid().ToString("N"))
$assetsDir = Join-Path $stage "Assets"
New-Item -ItemType Directory -Force -Path $assetsDir, $OutDir | Out-Null
Copy-Item $manifestSrc (Join-Path $stage "AppxManifest.xml") -Force
Copy-Item $logoSrc (Join-Path $assetsDir "StoreLogo.png") -Force

$msixPath = Join-Path $OutDir "UnlockZipSparse.msix"
$cerPath  = Join-Path $OutDir "UnlockZip.cer"
$pfxPath  = Join-Path $stage "UnlockZip.pfx"

& $makeappx pack /d $stage /p $msixPath /nv /o | Out-Null
if ($LASTEXITCODE -ne 0) { throw "makeappx pack failed" }

# Create self-signed code-signing cert for CN=UnlockZip
$cert = New-SelfSignedCertificate -Type Custom -Subject "CN=UnlockZip" `
  -KeyUsage DigitalSignature -FriendlyName "UnlockZip Win11 Context Menu" `
  -CertStoreLocation "Cert:\CurrentUser\My" `
  -TextExtension @("2.5.29.37={text}1.3.6.1.5.5.7.3.3", "2.5.29.19={text}") `
  -NotAfter (Get-Date).AddYears(10)

$pwd = ConvertTo-SecureString -String "UnlockZipSelfSign!" -Force -AsPlainText
Export-PfxCertificate -Cert $cert -FilePath $pfxPath -Password $pwd | Out-Null
Export-Certificate -Cert $cert -FilePath $cerPath | Out-Null
Remove-Item ("Cert:\CurrentUser\My\" + $cert.Thumbprint) -Force -ErrorAction SilentlyContinue

& $signtool sign /fd SHA256 /a /f $pfxPath /p "UnlockZipSelfSign!" $msixPath | Out-Null
if ($LASTEXITCODE -ne 0) { throw "signtool sign failed" }

Remove-Item $stage -Recurse -Force -ErrorAction SilentlyContinue
Write-Host "Built & signed Win11 Sparse Package: $msixPath + $cerPath"
