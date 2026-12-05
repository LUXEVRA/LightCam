#include "obs_creator_tools.hpp"

#include <fstream>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#endif

namespace lightcam::obs {

VirtualCameraStatus probe_windows_virtual_camera() {
#ifdef _WIN32
    HMODULE mfsensorgroup = LoadLibraryW(L"mfsensorgroup.dll");
    if (mfsensorgroup != nullptr) {
        FARPROC fn = GetProcAddress(mfsensorgroup, "MFCreateVirtualCamera");
        FreeLibrary(mfsensorgroup);
        if (fn != nullptr) {
            return {true, core::CapabilityState::Detected,
                    "Windows 11+ MFCreateVirtualCamera API detected in mfsensorgroup.dll."};
        }
    }
    return {false, core::CapabilityState::Unavailable,
            "MFCreateVirtualCamera requires Windows 11 (Build 22000+); use OBS Window Capture on Windows 10."};
#else
    return {false, core::CapabilityState::NotTested,
            "Windows Media Foundation Virtual Camera is unavailable on non-Windows hosts."};
#endif
}

std::vector<RecordingPreset> default_creator_recording_presets() {
    return {
        {"1080p60 Gaming Passthrough (MKV)", recording::RecordingContainer::MKV, 1920, 1080, 60, 20.0, true},
        {"1440p60 QHD Creator Passthrough (MKV)", recording::RecordingContainer::MKV, 2560, 1440, 60, 35.0, true},
        {"4K30 UHD High-Detail (MKV)", recording::RecordingContainer::MKV, 3840, 2160, 30, 50.0, true},
        {"4K60 UHD Master (MKV)", recording::RecordingContainer::MKV, 3840, 2160, 60, 80.0, true},
        {"1080p30 Compact Tutorial (MP4 - Requires FFmpeg LGPL)", recording::RecordingContainer::MP4, 1920, 1080, 30, 10.0, true}
    };
}

bool save_screenshot_bmp(
    const std::string& file_path,
    uint32_t width,
    uint32_t height,
    const uint8_t* rgb24_pixels) {

    if (file_path.empty() || width == 0 || height == 0 || rgb24_pixels == nullptr) {
        return false;
    }

    const uint32_t row_stride = ((width * 3U) + 3U) & ~3U;
    const uint32_t pixel_data_size = row_stride * height;
    const uint32_t file_size = 54U + pixel_data_size;

    uint8_t header[54] = {};
    header[0] = 'B';
    header[1] = 'M';
    header[2] = static_cast<uint8_t>(file_size & 0xFFU);
    header[3] = static_cast<uint8_t>((file_size >> 8) & 0xFFU);
    header[4] = static_cast<uint8_t>((file_size >> 16) & 0xFFU);
    header[5] = static_cast<uint8_t>((file_size >> 24) & 0xFFU);
    header[10] = 54;
    header[14] = 40; // BITMAPINFOHEADER
    header[18] = static_cast<uint8_t>(width & 0xFFU);
    header[19] = static_cast<uint8_t>((width >> 8) & 0xFFU);
    header[20] = static_cast<uint8_t>((width >> 16) & 0xFFU);
    header[21] = static_cast<uint8_t>((width >> 24) & 0xFFU);
    header[22] = static_cast<uint8_t>(height & 0xFFU);
    header[23] = static_cast<uint8_t>((height >> 8) & 0xFFU);
    header[24] = static_cast<uint8_t>((height >> 16) & 0xFFU);
    header[25] = static_cast<uint8_t>((height >> 24) & 0xFFU);
    header[26] = 1;  // Planes
    header[28] = 24; // 24-bit BGR

    std::ofstream f(file_path, std::ios::binary | std::ios::trunc);
    if (!f) return false;
    f.write(reinterpret_cast<const char*>(header), 54);

    std::vector<uint8_t> row_buf(row_stride, 0);
    // BMP stores rows bottom-to-top in BGR order
    for (uint32_t y = 0; y < height; ++y) {
        const uint32_t src_row = height - 1U - y;
        const uint8_t* src = rgb24_pixels + static_cast<size_t>(src_row) * width * 3U;
        for (uint32_t x = 0; x < width; ++x) {
            row_buf[x * 3U + 0] = src[x * 3U + 2]; // B
            row_buf[x * 3U + 1] = src[x * 3U + 1]; // G
            row_buf[x * 3U + 2] = src[x * 3U + 0]; // R
        }
        f.write(reinterpret_cast<const char*>(row_buf.data()), static_cast<std::streamsize>(row_stride));
    }
    return static_cast<bool>(f);
}

} // namespace lightcam::obs
