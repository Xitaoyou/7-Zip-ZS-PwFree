$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot
$dst = Join-Path $root "ThirdParty\WebView2"
if ((Test-Path "$dst\include\WebView2.h") -and (Test-Path "$dst\x64\WebView2LoaderStatic.lib") -and (Test-Path "$dst\arm64\WebView2LoaderStatic.lib")) {
    Write-Host "WebView2 SDK already present in $dst"
    exit 0
}
$tmp = Join-Path $env:TEMP ("wv2_sdk_" + [guid]::NewGuid().ToString("N"))
New-Item -ItemType Directory -Force -Path $tmp | Out-Null
try {
    $nupkg = Join-Path $tmp "wv2.zip"
    Write-Host "Downloading Microsoft.Web.WebView2 1.0.2903.40..."
    Invoke-WebRequest -Uri "https://www.nuget.org/api/v2/package/Microsoft.Web.WebView2/1.0.2903.40" -OutFile $nupkg
    $ext = Join-Path $tmp "pkg"
    Expand-Archive -Path $nupkg -DestinationPath $ext -Force
    $native = Join-Path $ext "build\native"
    New-Item -ItemType Directory -Force -Path "$dst\include","$dst\x64","$dst\arm64","$dst\x86" | Out-Null
    Copy-Item "$native\include\WebView2.h","$native\include\WebView2EnvironmentOptions.h" "$dst\include\" -Force
    Copy-Item "$native\x64\WebView2LoaderStatic.lib" "$dst\x64\" -Force
    Copy-Item "$native\arm64\WebView2LoaderStatic.lib" "$dst\arm64\" -Force
    Copy-Item "$native\x86\WebView2LoaderStatic.lib" "$dst\x86\" -Force
    Write-Host "Installed WebView2 SDK to $dst"
} finally {
    Remove-Item $tmp -Recurse -Force -ErrorAction SilentlyContinue
}
