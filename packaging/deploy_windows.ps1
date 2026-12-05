# LightCam Windows Deployment Script (Qt windeployqt + Verification)
param(
    [string]$BuildDir = "build",
    [string]$Config = "Release",
    [string]$DeployDir = "dist\deploy",
    [string]$QtBinDir = ""
)

$ErrorActionPreference = "Stop"

$desktopExe = Join-Path $BuildDir "$Config\LightCamDesktop.exe"
if (-not (Test-Path $desktopExe)) {
    throw "Required executable missing: $desktopExe"
}

$diagCandidates = @(
    (Join-Path $BuildDir "tools\LightCam.Diagnostics\$Config\lightcam_diagnostics.exe"),
    (Join-Path $BuildDir "$Config\lightcam_diagnostics.exe")
)
$diagExe = $diagCandidates | Where-Object { Test-Path $_ } | Select-Object -First 1
if (-not $diagExe) {
    throw "Required diagnostics executable missing. Checked: $($diagCandidates -join ', ')"
}

if (Test-Path $DeployDir) {
    Remove-Item -Recurse -Force $DeployDir
}
New-Item -ItemType Directory -Force -Path $DeployDir | Out-Null
New-Item -ItemType Directory -Force -Path (Join-Path $DeployDir "docs") | Out-Null

Copy-Item $desktopExe (Join-Path $DeployDir "LightCamDesktop.exe") -Force
Copy-Item $diagExe (Join-Path $DeployDir "lightcam_diagnostics.exe") -Force
Copy-Item "THIRD_PARTY_NOTICES.md" (Join-Path $DeployDir "THIRD_PARTY_NOTICES.md") -Force
Copy-Item "docs\USER_GUIDE.md" (Join-Path $DeployDir "docs\USER_GUIDE.md") -Force
Copy-Item "docs\TROUBLESHOOTING.md" (Join-Path $DeployDir "docs\TROUBLESHOOTING.md") -Force

$windeployqt = $null
if ($QtBinDir -and (Test-Path (Join-Path $QtBinDir "windeployqt.exe"))) {
    $windeployqt = Join-Path $QtBinDir "windeployqt.exe"
} elseif ($env:Qt6_DIR -and (Test-Path (Join-Path $env:Qt6_DIR "bin\windeployqt.exe"))) {
    $windeployqt = Join-Path $env:Qt6_DIR "bin\windeployqt.exe"
} else {
    $cmd = Get-Command windeployqt.exe -ErrorAction SilentlyContinue
    if ($cmd) { $windeployqt = $cmd.Source }
}

if (-not $windeployqt) {
    throw "Qt windeployqt.exe not found. Ensure Qt 6.7.3 bin directory is on PATH or pass -QtBinDir."
}

$modeFlag = if ($Config -eq "Debug") { "--debug" } else { "--release" }
Write-Output "[INFO] Running $windeployqt $modeFlag --compiler-runtime --no-translations on LightCamDesktop.exe"
& $windeployqt $modeFlag --compiler-runtime --no-translations --dir $DeployDir (Join-Path $DeployDir "LightCamDesktop.exe")
if ($LASTEXITCODE -ne 0) {
    throw "windeployqt failed with exit code $LASTEXITCODE"
}

$requiredFiles = @(
    "LightCamDesktop.exe",
    "lightcam_diagnostics.exe",
    "Qt6Core.dll",
    "Qt6Gui.dll",
    "Qt6Widgets.dll",
    "platforms\qwindows.dll",
    "THIRD_PARTY_NOTICES.md",
    "docs\USER_GUIDE.md",
    "docs\TROUBLESHOOTING.md"
)
foreach ($rel in $requiredFiles) {
    $full = Join-Path $DeployDir $rel
    if (-not (Test-Path $full)) {
        throw "Deployment verification failed — missing required runtime/doc file: $full"
    }
}

Write-Output "[INFO] Verifying LightCamDesktop.exe launches cleanly from deployment directory..."
$prevPlatform = $env:QT_QPA_PLATFORM
$env:QT_QPA_PLATFORM = "offscreen"
try {
    & (Join-Path $DeployDir "LightCamDesktop.exe") --version
    if ($LASTEXITCODE -ne 0) { throw "LightCamDesktop.exe --version failed with exit code $LASTEXITCODE" }

    & (Join-Path $DeployDir "LightCamDesktop.exe") --smoke-test
    if ($LASTEXITCODE -ne 0) { throw "LightCamDesktop.exe --smoke-test failed with exit code $LASTEXITCODE" }
} finally {
    $env:QT_QPA_PLATFORM = $prevPlatform
}

Write-Output "[PASS] Windows deployment directory verified at: $DeployDir"
