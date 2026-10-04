#pragma once

#include <windows.h>
#include <string>
#include <vector>

struct GpuAdapter {
    std::wstring vendor;
    std::wstring name;
    unsigned long long dedicated_mb = 0;
    int dxgi_index = -1;
    std::wstring init_args;
    bool h264 = false;
    bool hevc = false;
    bool av1 = false;
};

struct EncoderCapabilities {
    std::vector<GpuAdapter> gpus;
};

EncoderCapabilities ProbeGpuCapabilities(const std::wstring& ffmpegPath);
EncoderCapabilities GetCachedGpuCapabilities(const std::wstring& ffmpegPath = L"", bool forceRefresh = false);
std::wstring GpuCodecName(const std::wstring& vendor, const std::wstring& format);
bool GpuSupportsSettings(const std::wstring& codec, const std::wstring& chroma, int depth);
