# LightCam Portable Windows Build Packager (PowerShell)
param(
    [string]$BuildDir = "build\Release",
    [string]$OutZip = "dist\LightCam-Windows-x64-Portable.zip"
)
$ErrorActionPreference = "Stop"
New-Item -ItemType Directory -Force -Path "dist\LightCam-Portable" | Out-Null
Copy-Item "$BuildDir\*.exe" "dist\LightCam-Portable\" -ErrorAction SilentlyContinue
Copy-Item "THIRD_PARTY_NOTICES.md" "dist\LightCam-Portable\"
Copy-Item "docs\USER_GUIDE.md" "dist\LightCam-Portable\"
Copy-Item "docs\TROUBLESHOOTING.md" "dist\LightCam-Portable\"
Compress-Archive -Path "dist\LightCam-Portable\*" -DestinationPath $OutZip -Force
Write-Output "[OK] Created portable Windows archive: $OutZip"
