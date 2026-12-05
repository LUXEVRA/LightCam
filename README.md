# LightCam (`1.0.0-rc2`)

**LightCam** is a hardware-aware Android-to-Windows screen mirroring, creator recording, audio routing, and OBS workflow platform supporting all six core video quality profiles (`1920x1080@30/60`, `2560x1440@30/60` QHD, `3840x2160@30/60` 4K UHD) plus Native/Custom profiles and Portrait/Landscape orientation—with zero artificial 1080p caps or paywalls.

> **Current Designation:** Release Candidate (`1.0.0-rc2`). Not yet declared production `v1.0.0` until GitHub Actions builds and physical Android-to-Windows hardware verification pass end-to-end.

## Unified Version Matrix (`1.0.0-rc2`)
| Target | Version | Identifier / Output |
|---|---|---|
| Windows Desktop App | `1.0.0-rc2` (`1.0.0.2`) | `LightCamDesktop.exe` |
| Windows Installer (Inno Setup 6) | `1.0.0-rc2` | `LightCam-Setup-x64.exe` |
| Windows Portable Archive | `1.0.0-rc2` | `LightCam-Windows-x64-Portable.zip` |
| Android Companion App | `1.0.0-rc2` (`versionCode = 2`) | `com.lightcam.sender` / `LightCamSender-1.0.0-rc2-debug.apk` |

## Automated GitHub Actions Builds & Artifact Downloads
Two workflows automate Windows x64 and Android builds without requiring heavyweight local SDK installations on limited PCs:
1. **CI Build Workflow (`.github/workflows/windows-msvc-ci.yml`)** — runs on push/PR to `main` and manual dispatch:
   - **Windows x64 (`windows-latest`, VS 2022 MSVC x64, Qt 6.7.3):** Enforces `LIGHTCAM_BUILD_TESTS=ON`, `LIGHTCAM_BUILD_DIAGNOSTICS=ON`, `LIGHTCAM_BUILD_QT_UI=ON`, `LIGHTCAM_REQUIRE_QT_UI=ON`; builds Debug & Release (`--parallel 2`); runs CTest; deploys Qt runtime via `windeployqt`; smoke-tests `LightCamDesktop.exe --smoke-test`; builds `LightCam-Setup-x64.exe` (Inno Setup 6) and `LightCam-Windows-x64-Portable.zip`.
   - **Android (`ubuntu-latest`, Temurin JDK 17, Gradle 8.9, Android SDK 35, minSdk 29):** Runs `./gradlew --no-daemon --max-workers=2 testDebugUnitTest assembleDebug`; verifies ZIP integrity, `AndroidManifest.xml`, `com.lightcam.sender`, `versionName='1.0.0-rc2'`, and `application-debuggable`; optionally builds a signed release APK only when `ANDROID_KEYSTORE_*` secrets are configured.
   - **Named GitHub Actions Artifacts** (available under **Actions → latest workflow run → Artifacts**):
     - `LightCam-Windows-x64-Executable` (`LightCamDesktop.exe`)
     - `LightCam-Windows-x64-Installer` (`LightCam-Setup-x64.exe`)
     - `LightCam-Windows-x64-Portable` (`LightCam-Windows-x64-Portable.zip`)
     - `LightCam-Windows-x64-Logs-And-Tests` (CMake/CTest logs & JUnit XML)
     - `LightCam-Android-APK` (`LightCamSender-1.0.0-rc2-debug.apk`)
     - `LightCam-Android-Logs-And-Tests` (Gradle logs & JUnit test reports)
2. **Prerelease Publishing Workflow (`.github/workflows/release-rc.yml`)** — triggered by tag `v1.0.0-rc2`:
   - Runs Windows x64 and Android APK builds first; only if both succeed, publishes a **GitHub Prerelease** under **Releases → `v1.0.0-rc2`** attaching `LightCam-Setup-x64.exe`, `LightCam-Windows-x64-Portable.zip`, and `LightCamSender-1.0.0-rc2-debug.apk`.

## Android Gradle Wrapper Note
`android/LightCamSender/gradle/wrapper/gradle-wrapper.properties` (Gradle `8.9`), `gradlew`, and `gradlew.bat` are committed in the repository. Because the cloud build sandbox has no outbound network access, `gradle-wrapper.jar` is bootstrapped automatically in GitHub Actions via `gradle wrapper --gradle-version 8.9` if absent (or you can generate and commit it locally with `cd android/LightCamSender && gradle wrapper --gradle-version 8.9`).

## Optional Android Release Signing Secrets
Debug APK builds require **zero** secrets. To enable optional signed release APKs in GitHub Actions, configure repository secrets:
- `ANDROID_KEYSTORE_BASE64`
- `ANDROID_KEYSTORE_PASSWORD`
- `ANDROID_KEY_ALIAS`
- `ANDROID_KEY_PASSWORD`

Never commit keystores, passwords, or private certificates to Git.

## Documentation
- [Project Status](PROJECT_STATUS.md)
- [Release Notes](RELEASE_NOTES.md)
- [User Guide](docs/USER_GUIDE.md)
- [Troubleshooting](docs/TROUBLESHOOTING.md)
- [Third-Party Notices](THIRD_PARTY_NOTICES.md)
