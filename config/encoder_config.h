#pragma once

#include <windows.h>
#include <string>

struct EncoderConfig {
    static const int kConfigVersion = 2;

    std::wstring format = L"h264";
    std::wstring backend = L"gpu";
    std::wstring bitrate_mode = L"vbr";
    int bitrate_mbps = 15;
    bool audio_enabled = true;
    bool alpha_enabled = false;
    std::wstring alpha_format = L"prores4444";

    int bit_depth = 8;
    std::wstring chroma = L"yuv420p";
    std::wstring colorspace = L"bt709";
    std::wstring color_range = L"tv";

    bool keyframe_enabled = false;
    int keyframe_distance = 250;
    int compression_level = 5;
    std::wstring exr_compression = L"zip";
    double dwa_level = 45.0;

    std::wstring container = L"mp4";
    bool merge_audio = true;

    std::wstring ffmpeg_path;
    int ui_language = 0;

    static std::wstring GetDefaultIniPath();
    static std::wstring GetConfigDirectory();
    static std::wstring GetLogDirectoryPath();
    static std::wstring ResolveExecutable(const std::wstring& name, const std::wstring& customPath);
    static std::wstring NormalizeChroma(std::wstring value);
    int ResolvedLanguage() const;
    void ValidateAndCorrect();
    std::wstring EffectiveFormat() const;
    bool IsImageSequence() const;
    bool IsProRes() const;
    bool UsesYuv() const;
    bool UsesBitrate() const;
    bool UsesHardwareBackend() const;
    bool Load(const std::wstring& path = L"");
    bool Save(const std::wstring& path = L"") const;
};
