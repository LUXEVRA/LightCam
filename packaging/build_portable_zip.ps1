# LightCam Portable Windows Build Packager (PowerShell)
param(
    [string]$DeployDir = "dist\deploy",
    [string]$OutZip = "dist\LightCam-Windows-x64-Portable.zip"
)

$ErrorActionPreference = "Stop"

if (-not (Test-Path (Join-Path $DeployDir "LightCamDesktop.exe"))) {
    throw "Deployment directory missing LightCamDesktop.exe: $DeployDir. Run packaging\deploy_windows.ps1 first."
}
if (-not (Test-Path (Join-Path $DeployDir "Qt6Widgets.dll"))) {
    throw "Deployment directory missing Qt runtime DLLs (Qt6Widgets.dll). Do not package bare executables without Qt dependencies."
}

$outParent = Split-Path -Parent $OutZip
if ($outParent) {
    New-Item -ItemType Directory -Force -Path $outParent | Out-Null
}
if (Test-Path $OutZip) {
    Remove-Item -Force $OutZip
}

Compress-Archive -Path (Join-Path $DeployDir "*") -DestinationPath $OutZip -Force

# Verify resulting ZIP contains all required runtime files
Add-Type -AssemblyName System.IO.Compression.FileSystem
$zip = [System.IO.Compression.ZipFile]::OpenRead((Resolve-Path $OutZip).Path)
try {
    $entries = $zip.Entries | ForEach-Object { $_.FullName.Replace('\', '/') }
    $required = @(
        "LightCamDesktop.exe",
        "lightcam_diagnostics.exe",
        "Qt6Core.dll",
        "Qt6Gui.dll",
        "Qt6Widgets.dll",
        "platforms/qwindows.dll",
        "THIRD_PARTY_NOTICES.md",
        "docs/USER_GUIDE.md",
        "docs/TROUBLESHOOTING.md"
    )
    foreach ($req in $required) {
        if ($entries -notcontains $req) {
            throw "Portable ZIP verification failed — missing entry: $req"
        }
    }
    Write-Output "[PASS] Created and verified portable Windows archive: $OutZip ($($entries.Count) entries)"
} finally {
    $zip.Dispose()
}
