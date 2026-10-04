#include "gpu_capabilities.h"
#include "encoder_controller.h"
#include "../config/encoder_config.h"

#include <algorithm>
#include <sstream>
#include <dxgi.h>

namespace {
    bool Contains(const std::wstring& s, const wchar_t* part) {
        return s.find(part) != std::wstring::npos;
    }

    int VendorRank(const std::wstring& vendor) {
        if (vendor == L"nvidia") return 0;
        if (vendor == L"intel") return 1;
        return 2;
    }

    std::wstring VendorFromId(UINT id) {
        if (id == 0x10DE) return L"nvidia";
        if (id == 0x8086) return L"intel";
        if (id == 0x1002 || id == 0x1022) return L"amd";
        return std::wstring();
    }

    struct DxgiAdapterInfo {
        std::wstring vendor;
        std::wstring name;
        unsigned long long dedicated_mb = 0;
        int index = -1;
        UINT device_id = 0;
        LONGLONG driver_version = 0;
    };

    bool EnumerateDxgiAdapters(std::vector<DxgiAdapterInfo>& out) {
        IDXGIFactory1* factory = nullptr;
        if (FAILED(CreateDXGIFactory1(__uuidof(IDXGIFactory1), reinterpret_cast<void**>(&factory))) || !factory) {
            return false;
        }
        IDXGIAdapter1* adapter = nullptr;
        for (UINT i = 0; factory->EnumAdapters1(i, &adapter) != DXGI_ERROR_NOT_FOUND; ++i) {
            if (!adapter) continue;
            DXGI_ADAPTER_DESC1 desc;
            if (SUCCEEDED(adapter->GetDesc1(&desc)) && !(desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE)) {
                std::wstring vendor = VendorFromId(desc.VendorId);
                if (!vendor.empty()) {
                    DxgiAdapterInfo info;
                    info.vendor = vendor;
                    info.name = desc.Description;
                    info.dedicated_mb = static_cast<unsigned long long>(desc.DedicatedVideoMemory) / (1024ULL * 1024ULL);
                    info.index = static_cast<int>(i);
                    info.device_id = desc.DeviceId;
                    LARGE_INTEGER umd;
                    if (SUCCEEDED(adapter->CheckInterfaceSupport(__uuidof(IDXGIDevice), &umd))) {
                        info.driver_version = umd.QuadPart;
                    }
                    out.push_back(info);
                }
            }
            adapter->Release();
            adapter = nullptr;
        }
        factory->Release();
        return true;
    }

    std::vector<GpuAdapter> DetectGpuAdapters() {
        std::vector<GpuAdapter> gpus;
        std::vector<DxgiAdapterInfo> infos;
        if (EnumerateDxgiAdapters(infos)) {
            for (const auto& info : infos) {
                GpuAdapter g;
                g.vendor = info.vendor;
                g.name = info.name;
                g.dedicated_mb = info.dedicated_mb;
                g.dxgi_index = info.index;
                gpus.push_back(g);
            }
        } else {
            for (const wchar_t* v : { L"nvidia", L"intel", L"amd" }) {
                GpuAdapter g;
                g.vendor = v;
                g.name = v;
                gpus.push_back(g);
            }
        }
        for (auto& g : gpus) {
            int sameVendor = 0;
            for (const auto& other : gpus) {
                if (other.vendor == g.vendor) ++sameVendor;
            }
            bool pick = sameVendor > 1 && g.dxgi_index >= 0;
            std::wstring d3d = L" -init_hw_device d3d11va=mmdgpu:" + std::to_wstring(g.dxgi_index);
            if (g.vendor == L"intel") {
                g.init_args = pick ? d3d + L" -init_hw_device qsv=hw@mmdgpu -filter_hw_device hw"
                                   : std::wstring(L" -init_hw_device qsv=hw -filter_hw_device hw");
            } else if (pick) {
                g.init_args = d3d;
            }
        }
        std::stable_sort(gpus.begin(), gpus.end(), [](const GpuAdapter& a, const GpuAdapter& b) {
            if (a.dedicated_mb != b.dedicated_mb) return a.dedicated_mb > b.dedicated_mb;
            if (VendorRank(a.vendor) != VendorRank(b.vendor)) return VendorRank(a.vendor) < VendorRank(b.vendor);
            return a.dxgi_index < b.dxgi_index;
        });
        return gpus;
    }

    std::wstring CapabilitySignature(const std::wstring& ffmpegPath) {
        std::wostringstream oss;
        oss << ffmpegPath;
        WIN32_FILE_ATTRIBUTE_DATA fad;
        if (GetFileAttributesExW(ffmpegPath.c_str(), GetFileExInfoStandard, &fad)) {
            oss << L"|" << fad.ftLastWriteTime.dwHighDateTime << L"." << fad.ftLastWriteTime.dwLowDateTime
                << L"|" << fad.nFileSizeLow;
        }
        std::vector<DxgiAdapterInfo> infos;
        EnumerateDxgiAdapters(infos);
        for (const auto& info : infos) {
            oss << L"|" << info.index << L":" << info.vendor << L":" << std::hex << info.device_id << L":" << info.driver_version
                << std::dec << L":" << info.dedicated_mb;
        }
        return oss.str();
    }
}

std::wstring GpuCodecName(const std::wstring& vendor, const std::wstring& format) {
    std::wstring base = (format == L"hevc") ? L"hevc" : ((format == L"av1" || format == L"av1webm") ? L"av1" : L"h264");
    if (vendor == L"nvidia") return base + L"_nvenc";
    if (vendor == L"intel") return base + L"_qsv";
    return base + L"_amf";
}

bool GpuSupportsSettings(const std::wstring& codec, const std::wstring& chroma, int depth) {
    bool nv = Contains(codec, L"nvenc");
    if (chroma == L"yuv422p") return false;
    if (Contains(codec, L"h264")) {
        if (depth == 10) return false;
        return chroma == L"yuv420p" || (chroma == L"yuv444p" && nv);
    }
    if (Contains(codec, L"hevc")) {
        return chroma == L"yuv420p" || (chroma == L"yuv444p" && nv);
    }
    return chroma == L"yuv420p";
}

EncoderCapabilities ProbeGpuCapabilities(const std::wstring& ffmpegPath) {
    EncoderCapabilities caps;
    std::wstring resolvedFfmpeg = EncoderConfig::ResolveExecutable(L"ffmpeg", ffmpegPath);
    caps.gpus = DetectGpuAdapters();
    for (auto& g : caps.gpus) {
        std::wstring preset = (g.vendor == L"nvidia") ? L"p4" : ((g.vendor == L"intel") ? L"medium" : L"balanced");
        std::wstring pix = (g.vendor == L"intel") ? L"nv12" : L"yuv420p";
        g.h264 = EncoderController::ProbeCodec(resolvedFfmpeg, GpuCodecName(g.vendor, L"h264"), g.init_args, preset, pix);
        g.hevc = EncoderController::ProbeCodec(resolvedFfmpeg, GpuCodecName(g.vendor, L"hevc"), g.init_args, preset, pix);
        g.av1 = EncoderController::ProbeCodec(resolvedFfmpeg, GpuCodecName(g.vendor, L"av1"), g.init_args, preset, pix);
    }
    return caps;
}

EncoderCapabilities GetCachedGpuCapabilities(const std::wstring& ffmpegPath, bool forceRefresh) {
    std::wstring ini = EncoderConfig::GetDefaultIniPath();
    std::wstring resolved = EncoderConfig::ResolveExecutable(L"ffmpeg", ffmpegPath);
    std::wstring signature = CapabilitySignature(resolved);
    if (!forceRefresh) {
        int cached = GetPrivateProfileIntW(L"hardware", L"cached", 0, ini.c_str());
        wchar_t sigBuf[2048] = {};
        GetPrivateProfileStringW(L"hardware", L"signature", L"", sigBuf, 2048, ini.c_str());
        if (cached == 2 && signature == sigBuf) {
            EncoderCapabilities caps;
            int count = GetPrivateProfileIntW(L"hardware", L"gpu_count", 0, ini.c_str());
            for (int i = 0; i < count && i < 16; ++i) {
                std::wstring p = L"gpu" + std::to_wstring(i) + L"_";
                wchar_t buf[1024] = {};
                GpuAdapter g;
                GetPrivateProfileStringW(L"hardware", (p + L"vendor").c_str(), L"", buf, 1024, ini.c_str());
                g.vendor = buf;
                GetPrivateProfileStringW(L"hardware", (p + L"name").c_str(), L"", buf, 1024, ini.c_str());
                g.name = buf;
                GetPrivateProfileStringW(L"hardware", (p + L"args").c_str(), L"", buf, 1024, ini.c_str());
                g.init_args = buf;
                if (!g.init_args.empty()) g.init_args = L" " + g.init_args;
                g.dedicated_mb = static_cast<unsigned long long>(GetPrivateProfileIntW(L"hardware", (p + L"memory_mb").c_str(), 0, ini.c_str()));
                g.dxgi_index = static_cast<int>(GetPrivateProfileIntW(L"hardware", (p + L"dxgi").c_str(), -1, ini.c_str()));
                g.h264 = GetPrivateProfileIntW(L"hardware", (p + L"h264").c_str(), 0, ini.c_str()) != 0;
                g.hevc = GetPrivateProfileIntW(L"hardware", (p + L"hevc").c_str(), 0, ini.c_str()) != 0;
                g.av1 = GetPrivateProfileIntW(L"hardware", (p + L"av1").c_str(), 0, ini.c_str()) != 0;
                if (!g.vendor.empty()) caps.gpus.push_back(g);
            }
            return caps;
        }
    }

    EncoderCapabilities caps = ProbeGpuCapabilities(ffmpegPath);
    WritePrivateProfileStringW(L"hardware", NULL, NULL, ini.c_str());
    WritePrivateProfileStringW(L"hardware", L"cached", L"2", ini.c_str());
    WritePrivateProfileStringW(L"hardware", L"signature", signature.c_str(), ini.c_str());
    WritePrivateProfileStringW(L"hardware", L"gpu_count", std::to_wstring(caps.gpus.size()).c_str(), ini.c_str());
    for (size_t i = 0; i < caps.gpus.size(); ++i) {
        const GpuAdapter& g = caps.gpus[i];
        std::wstring p = L"gpu" + std::to_wstring(i) + L"_";
        std::wstring args = g.init_args;
        if (!args.empty() && args[0] == L' ') args.erase(0, 1);
        WritePrivateProfileStringW(L"hardware", (p + L"vendor").c_str(), g.vendor.c_str(), ini.c_str());
        WritePrivateProfileStringW(L"hardware", (p + L"name").c_str(), g.name.c_str(), ini.c_str());
        WritePrivateProfileStringW(L"hardware", (p + L"memory_mb").c_str(), std::to_wstring(g.dedicated_mb).c_str(), ini.c_str());
        WritePrivateProfileStringW(L"hardware", (p + L"dxgi").c_str(), std::to_wstring(g.dxgi_index).c_str(), ini.c_str());
        WritePrivateProfileStringW(L"hardware", (p + L"args").c_str(), args.c_str(), ini.c_str());
        WritePrivateProfileStringW(L"hardware", (p + L"h264").c_str(), g.h264 ? L"1" : L"0", ini.c_str());
        WritePrivateProfileStringW(L"hardware", (p + L"hevc").c_str(), g.hevc ? L"1" : L"0", ini.c_str());
        WritePrivateProfileStringW(L"hardware", (p + L"av1").c_str(), g.av1 ? L"1" : L"0", ini.c_str());
    }
    return caps;
}

