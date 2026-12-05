#include "win_system_probe.hpp"

#ifdef _WIN32

#include <windows.h>
#include <intrin.h>

#include <array>
#include <cstring>
#include <vector>

namespace lightcam::diagnostics {
namespace {

using RtlGetVersionFn = LONG(WINAPI*)(PRTL_OSVERSIONINFOW);

std::string query_cpu_brand_string() {
    int cpu_info[4] = {0, 0, 0, 0};
    __cpuid(cpu_info, 0x80000000);
    const unsigned int max_ext_id = static_cast<unsigned int>(cpu_info[0]);
    if (max_ext_id < 0x80000004) {
        return "Unknown x64 CPU";
    }

    char brand[49] = {};
    for (unsigned int i = 0; i < 3; ++i) {
        __cpuid(cpu_info, static_cast<int>(0x80000002 + i));
        std::memcpy(brand + i * 16, cpu_info, sizeof(cpu_info));
    }
    brand[48] = '\0';

    std::string result(brand);
    while (!result.empty() && result.front() == ' ') {
        result.erase(result.begin());
    }
    while (!result.empty() && result.back() == ' ') {
        result.pop_back();
    }
    return result.empty() ? "Unknown x64 CPU" : result;
}

uint32_t count_physical_cores() {
    DWORD buffer_len = 0;
    GetLogicalProcessorInformationEx(RelationProcessorCore, nullptr, &buffer_len);
    if (buffer_len == 0) {
        return 0;
    }

    std::vector<uint8_t> buffer(buffer_len);
    auto* ptr = reinterpret_cast<PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX>(buffer.data());
    if (!GetLogicalProcessorInformationEx(RelationProcessorCore, ptr, &buffer_len)) {
        return 0;
    }

    uint32_t cores = 0;
    DWORD offset = 0;
    while (offset < buffer_len) {
        auto* current = reinterpret_cast<PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX>(buffer.data() + offset);
        if (current->Relationship == RelationProcessorCore) {
            ++cores;
        }
        if (current->Size == 0) {
            break;
        }
        offset += current->Size;
    }
    return cores;
}

} // namespace

WindowsSystemInfo probe_windows_system() {
    WindowsSystemInfo info;
    info.architecture = "x64";

    // Query true Windows version via ntdll!RtlGetVersion (bypasses manifest shims).
    HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
    if (ntdll != nullptr) {
        auto rtl_get_version = reinterpret_cast<RtlGetVersionFn>(GetProcAddress(ntdll, "RtlGetVersion"));
        if (rtl_get_version != nullptr) {
            RTL_OSVERSIONINFOW osvi = {};
            osvi.dwOSVersionInfoSize = sizeof(osvi);
            if (rtl_get_version(&osvi) == 0) {
                info.major_version = osvi.dwMajorVersion;
                info.minor_version = osvi.dwMinorVersion;
                info.build_number = osvi.dwBuildNumber;
                if (info.major_version == 10 && info.build_number >= 22000) {
                    info.os_name = "Windows 11";
                } else if (info.major_version == 10) {
                    info.os_name = "Windows 10";
                } else {
                    info.os_name = "Windows " + std::to_string(info.major_version) + "." + std::to_string(info.minor_version);
                }
            }
        }
    }

    // CPU brand, physical cores, and logical threads
    info.cpu_brand = query_cpu_brand_string();
    SYSTEM_INFO sys_info = {};
    GetNativeSystemInfo(&sys_info);
    info.logical_threads = sys_info.dwNumberOfProcessors;
    info.physical_cores = count_physical_cores();
    if (info.physical_cores == 0) {
        info.physical_cores = info.logical_threads;
    }

    // Memory status
    MEMORYSTATUSEX mem_status = {};
    mem_status.dwLength = sizeof(mem_status);
    if (GlobalMemoryStatusEx(&mem_status)) {
        info.total_ram_mb = mem_status.ullTotalPhys / (1024ULL * 1024ULL);
        info.available_ram_mb = mem_status.ullAvailPhys / (1024ULL * 1024ULL);
    }

    info.probe_state = CapabilityState::Detected;
    info.note = "Queried via Win32 RtlGetVersion, CPUID, GetLogicalProcessorInformationEx, and GlobalMemoryStatusEx.";
    return info;
}

} // namespace lightcam::diagnostics

#else

namespace lightcam::diagnostics {

WindowsSystemInfo probe_windows_system() {
    WindowsSystemInfo info;
    info.probe_state = CapabilityState::NotTested;
    info.os_name = "Non-Windows Host";
    info.note = "Windows system APIs are unavailable on this host OS; run on Windows 10/11 x64.";
    return info;
}

} // namespace lightcam::diagnostics

#endif
