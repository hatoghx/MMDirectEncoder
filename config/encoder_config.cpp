#include "encoder_config.h"
#include "win_util.h"
#include "templates.h"

#include <shlobj.h>
#include <algorithm>
#include <vector>

extern HINSTANCE g_hInst;

namespace {
    std::wstring TrimString(std::wstring s) {
        const size_t first = s.find_first_not_of(L" \t\r\n");
        if (first == std::wstring::npos) return L"";
        const size_t last = s.find_last_not_of(L" \t\r\n");
        return s.substr(first, last - first + 1);
    }

    std::wstring LowerString(std::wstring s) {
        for (auto& ch : s) {
            if (ch >= L'A' && ch <= L'Z') {
                ch = static_cast<wchar_t>(ch - L'A' + L'a');
            }
        }
        return s;
    }

    std::wstring GetModuleDir(HMODULE hMod) {
        std::vector<wchar_t> buf(32768);
        DWORD len = GetModuleFileNameW(hMod, buf.data(), static_cast<DWORD>(buf.size()));
        if (len == 0 || len >= buf.size()) return L"";
        std::wstring p(buf.data(), len);
        size_t pos = p.find_last_of(L"\\/");
        return pos == std::wstring::npos ? L"" : p.substr(0, pos);
    }
}

std::wstring EncoderConfig::GetDefaultIniPath() {
    std::wstring dllDir = GetModuleDir(g_hInst);
    if (!dllDir.empty()) {
        std::wstring localIni = dllDir + L"\\MMDirectEncoder.ini";
        if (winutil::FileExists(localIni)) {
            return localIni;
        }
    }
    wchar_t localAppData[MAX_PATH] = {};
    if (SUCCEEDED(SHGetFolderPathW(NULL, CSIDL_LOCAL_APPDATA, NULL, 0, localAppData))) {
        std::wstring baseDir = std::wstring(localAppData) + L"\\MMDirectEncoder";
        CreateDirectoryW(baseDir.c_str(), NULL);
        return baseDir + L"\\MMDirectEncoder.ini";
    }
    if (!dllDir.empty()) {
        return dllDir + L"\\MMDirectEncoder.ini";
    }
    return L"MMDirectEncoder.ini";
}

std::wstring EncoderConfig::GetLogDirectoryPath() {
    std::wstring dllDir = GetModuleDir(g_hInst);
    if (!dllDir.empty()) {
        std::wstring localLogs = dllDir + L"\\logs";
        if (winutil::FileExists(dllDir + L"\\MMDirectEncoder.ini") || winutil::FileExists(localLogs)) {
            CreateDirectoryW(localLogs.c_str(), NULL);
            return localLogs;
        }
    }
    wchar_t localAppData[MAX_PATH] = {};
    if (SUCCEEDED(SHGetFolderPathW(NULL, CSIDL_LOCAL_APPDATA, NULL, 0, localAppData))) {
        std::wstring logDir = std::wstring(localAppData) + L"\\MMDirectEncoder\\logs";
        CreateDirectoryW(logDir.c_str(), NULL);
        return logDir;
    }
    wchar_t tempDir[MAX_PATH] = {};
    GetTempPathW(MAX_PATH, tempDir);
    std::wstring logDir = std::wstring(tempDir) + L"MMDirectEncoder\\logs";
    CreateDirectoryW(logDir.c_str(), NULL);
    return logDir;
}

std::wstring EncoderConfig::ResolveExecutable(const std::wstring& name, const std::wstring& customPath) {
    if (winutil::IsAbsolutePath(customPath) && winutil::FileExists(customPath)) {
        return customPath;
    }

    std::wstring dllDir = GetModuleDir(g_hInst);
    if (dllDir.empty()) return std::wstring();
    std::wstring binCand = dllDir + L"\\bin\\" + name + L".exe";
    if (winutil::FileExists(binCand)) return binCand;
    std::wstring dirCand = dllDir + L"\\" + name + L".exe";
    if (winutil::FileExists(dirCand)) return dirCand;
    return binCand;
}

std::wstring EncoderConfig::NormalizeChroma(std::wstring value) {
    if (value.size() > 4 && value.compare(value.size() - 4, 4, L"10le") == 0) {
        value.erase(value.size() - 4);
    }
    if (value != L"yuv420p" && value != L"yuv422p" && value != L"yuv444p") {
        value = L"yuv420p";
    }
    return value;
}

std::wstring EncoderConfig::GetConfigDirectory() {
    std::wstring ini = GetDefaultIniPath();
    size_t pos = ini.find_last_of(L"\\/");
    return pos == std::wstring::npos ? std::wstring(L".") : ini.substr(0, pos);
}

int EncoderConfig::ResolvedLanguage() const {
    if (ui_language == 1 || ui_language == 2) return ui_language;
    return PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_JAPANESE ? 1 : 2;
}

namespace {
    bool IsVideoFormat(const std::wstring& f) {
        return f == L"h264" || f == L"hevc" || f == L"av1" || f == L"prores422" || f == L"prores422hq" || f == L"vp9" || f == L"av1webm";
    }

    bool IsAlphaFormat(const std::wstring& f) {
        return f == L"prores4444" || f == L"prores4444xq" || f == L"vp9" || f == L"png" || f == L"exr";
    }

    bool IsExrCompression(const std::wstring& c) {
        return c == L"none" || c == L"rle" || c == L"zips" || c == L"zip" || c == L"piz" || c == L"pxr24" ||
               c == L"b44" || c == L"b44a" || c == L"dwaa" || c == L"dwab";
    }
}

std::wstring EncoderConfig::EffectiveFormat() const {
    return alpha_enabled ? alpha_format : format;
}

bool EncoderConfig::IsImageSequence() const {
    std::wstring f = EffectiveFormat();
    return f == L"jpg" || f == L"png" || f == L"exr";
}

bool EncoderConfig::IsProRes() const {
    return EffectiveFormat().compare(0, 6, L"prores") == 0;
}

bool EncoderConfig::UsesYuv() const {
    std::wstring f = EffectiveFormat();
    return f == L"h264" || f == L"hevc" || f == L"av1" || f == L"av1webm" || f == L"vp9" || IsProRes();
}

bool EncoderConfig::UsesBitrate() const {
    std::wstring f = EffectiveFormat();
    return f == L"h264" || f == L"hevc" || f == L"av1" || f == L"av1webm" || f == L"vp9";
}

bool EncoderConfig::UsesHardwareBackend() const {
    return !alpha_enabled && (format == L"h264" || format == L"hevc" || format == L"av1" || format == L"av1webm");
}

void EncoderConfig::ValidateAndCorrect() {
    if (format == L"prores") format = L"prores422hq";
    if (format == L"jpeg") format = L"jpg";
    if (alpha_format == L"prores") alpha_format = L"prores4444";
    if (!IsVideoFormat(format) && format != L"jpg" && format != L"png" && format != L"exr") {
        format = L"h264";
    }
    if (!IsAlphaFormat(alpha_format)) {
        alpha_format = L"prores4444";
    }

    std::wstring f = EffectiveFormat();
    if (f == L"h264" || f == L"hevc" || f == L"av1" || f == L"av1webm") {
        container = (f == L"av1webm") ? L"webm" : L"mp4";
        chroma = NormalizeChroma(chroma);
        if (f == L"av1" || f == L"av1webm") chroma = L"yuv420p";
    } else if (IsProRes()) {
        container = L"mov";
    } else if (f == L"vp9") {
        container = L"webm";
        if (!alpha_enabled) chroma = NormalizeChroma(chroma);
    } else {
        container = f;
    }

    if (backend != L"gpu" && backend != L"cpu") backend = L"gpu";
    if (bitrate_mode != L"vbr" && bitrate_mode != L"cbr") bitrate_mode = L"vbr";
    bitrate_mbps = (std::max)(1, (std::min)(500, bitrate_mbps));
    if (colorspace != L"bt709" && colorspace != L"bt601") colorspace = L"bt709";
    if (color_range != L"tv" && color_range != L"pc") color_range = L"tv";
    if (bit_depth != 8 && bit_depth != 10) bit_depth = 8;
    if (keyframe_distance <= 0) keyframe_distance = 250;
    keyframe_distance = (std::min)(1000, keyframe_distance);
    compression_level = (std::max)(0, (std::min)(9, compression_level));
    if (!IsExrCompression(exr_compression)) exr_compression = L"zip";
    if (!(dwa_level >= 1.0)) dwa_level = 45.0;
    if (dwa_level > 2000.0) dwa_level = 2000.0;
}

static std::wstring ToFullPath(const std::wstring& path) {
    wchar_t full[MAX_PATH] = {};
    if (GetFullPathNameW(path.c_str(), MAX_PATH, full, NULL) > 0) {
        return std::wstring(full);
    }
    return path;
}

bool EncoderConfig::Load(const std::wstring& path) {
    std::wstring ini = ToFullPath(path.empty() ? GetDefaultIniPath() : path);
    if (!winutil::FileExists(ini)) {
        *this = EncoderConfig();
        ApplyDefaultTemplate(*this);
        ValidateAndCorrect();
        return false;
    }

    if (GetPrivateProfileIntW(L"general", L"config_version", 0, ini.c_str()) < kConfigVersion) {
        *this = EncoderConfig();
        ApplyDefaultTemplate(*this);
        ValidateAndCorrect();
        Save(ini);
        return true;
    }

    wchar_t buf[2048] = {};
    auto ReadStr = [&](const wchar_t* sec, const wchar_t* key, const wchar_t* def) {
        GetPrivateProfileStringW(sec, key, def, buf, 2048, ini.c_str());
        return LowerString(TrimString(buf));
    };
    auto ReadInt = [&](const wchar_t* sec, const wchar_t* key, int def) {
        return static_cast<int>(GetPrivateProfileIntW(sec, key, def, ini.c_str()));
    };

    ui_language = ReadInt(L"general", L"language", 0);
    if (ui_language < 0 || ui_language > 2) ui_language = 0;

    format = ReadStr(L"video", L"format", L"h264");
    backend = ReadStr(L"video", L"backend", L"gpu");
    bitrate_mode = ReadStr(L"video", L"bitrate_mode", L"vbr");
    bitrate_mbps = ReadInt(L"video", L"bitrate_mbps", 15);
    audio_enabled = ReadInt(L"video", L"audio_enabled", 1) != 0;
    alpha_enabled = ReadInt(L"video", L"alpha_enabled", 0) != 0;
    alpha_format = ReadStr(L"video", L"alpha_format", L"prores4444");

    bit_depth = ReadInt(L"advanced", L"bit_depth", 8);
    chroma = ReadStr(L"advanced", L"chroma", L"yuv420p");
    colorspace = ReadStr(L"advanced", L"colorspace", L"bt709");
    color_range = ReadStr(L"advanced", L"color_range", L"tv");
    keyframe_enabled = ReadInt(L"advanced", L"keyframe_enabled", 0) != 0;
    keyframe_distance = ReadInt(L"advanced", L"keyframe_distance", 250);
    compression_level = ReadInt(L"advanced", L"compression_level", 5);
    exr_compression = ReadStr(L"advanced", L"exr_compression", L"zip");
    dwa_level = _wtof(ReadStr(L"advanced", L"dwa_level", L"45").c_str());

    container = ReadStr(L"output", L"container", L"mp4");
    merge_audio = ReadInt(L"output", L"merge_audio", 1) != 0;

    GetPrivateProfileStringW(L"paths", L"ffmpeg", L"", buf, 2048, ini.c_str());
    ffmpeg_path = TrimString(buf);

    ValidateAndCorrect();
    return true;
}

bool EncoderConfig::Save(const std::wstring& path) const {
    std::wstring ini = ToFullPath(path.empty() ? GetDefaultIniPath() : path);

    auto WriteInt = [&](const wchar_t* sec, const wchar_t* key, int val) {
        WritePrivateProfileStringW(sec, key, std::to_wstring(val).c_str(), ini.c_str());
    };
    auto WriteStr = [&](const wchar_t* sec, const wchar_t* key, const std::wstring& val) {
        WritePrivateProfileStringW(sec, key, val.c_str(), ini.c_str());
    };

    for (const wchar_t* sec : { L"general", L"video", L"advanced", L"output", L"paths" }) {
        WritePrivateProfileStringW(sec, NULL, NULL, ini.c_str());
    }

    WriteInt(L"general", L"config_version", kConfigVersion);
    WriteInt(L"general", L"language", ui_language);

    WriteStr(L"video", L"format", format);
    WriteStr(L"video", L"backend", backend);
    WriteStr(L"video", L"bitrate_mode", bitrate_mode);
    WriteInt(L"video", L"bitrate_mbps", bitrate_mbps);
    WriteInt(L"video", L"audio_enabled", audio_enabled ? 1 : 0);
    WriteInt(L"video", L"alpha_enabled", alpha_enabled ? 1 : 0);
    WriteStr(L"video", L"alpha_format", alpha_format);

    WriteInt(L"advanced", L"bit_depth", bit_depth);
    WriteStr(L"advanced", L"chroma", chroma);
    WriteStr(L"advanced", L"colorspace", colorspace);
    WriteStr(L"advanced", L"color_range", color_range);
    WriteInt(L"advanced", L"keyframe_enabled", keyframe_enabled ? 1 : 0);
    WriteInt(L"advanced", L"keyframe_distance", keyframe_distance);
    WriteInt(L"advanced", L"compression_level", compression_level);
    WriteStr(L"advanced", L"exr_compression", exr_compression);
    wchar_t dwa[64];
    swprintf_s(dwa, L"%.2f", dwa_level);
    WriteStr(L"advanced", L"dwa_level", dwa);

    WriteStr(L"output", L"container", container);
    WriteInt(L"output", L"merge_audio", merge_audio ? 1 : 0);

    WriteStr(L"paths", L"ffmpeg", ffmpeg_path);

    return true;
}
