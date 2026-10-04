#include "templates.h"
#include "win_util.h"

#include <cstdio>
#include <cwchar>
#include <utility>

namespace {
    const wchar_t kBuiltinShare[] = L"builtin:share";
    const wchar_t kBuiltinHighQuality[] = L"builtin:hq";
    const wchar_t kBuiltinHighQualityAlpha[] = L"builtin:hq_alpha";
    const wchar_t kBuiltinSequence[] = L"builtin:sequence";

    std::wstring Utf8ToWideLocal(const std::string& s) {
        if (s.empty()) return std::wstring();
        int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), NULL, 0);
        if (n <= 0) return std::wstring();
        std::wstring w(static_cast<size_t>(n), L'\0');
        MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), &w[0], n);
        return w;
    }

    std::wstring TemplatesPath() {
        return EncoderConfig::GetConfigDirectory() + L"\\templates.json";
    }

    struct JsonValue {
        enum Type { Null, Bool, Number, String, Array, Object } type = Null;
        bool b = false;
        double n = 0.0;
        std::wstring s;
        std::vector<JsonValue> items;
        std::vector<std::pair<std::wstring, JsonValue>> members;

        const JsonValue* Get(const wchar_t* key) const {
            for (const auto& m : members) {
                if (m.first == key) return &m.second;
            }
            return nullptr;
        }
    };

    class JsonParser {
    public:
        explicit JsonParser(const std::wstring& text) : m_text(text) {}

        bool Parse(JsonValue& out) {
            SkipSpace();
            if (!ParseValue(out)) return false;
            SkipSpace();
            return m_pos == m_text.size();
        }

    private:
        const std::wstring& m_text;
        size_t m_pos = 0;

        void SkipSpace() {
            while (m_pos < m_text.size() && (m_text[m_pos] == L' ' || m_text[m_pos] == L'\t' || m_text[m_pos] == L'\r' || m_text[m_pos] == L'\n')) {
                ++m_pos;
            }
        }

        bool Match(const wchar_t* word) {
            size_t len = wcslen(word);
            if (m_text.compare(m_pos, len, word) != 0) return false;
            m_pos += len;
            return true;
        }

        bool ParseValue(JsonValue& out) {
            if (m_pos >= m_text.size()) return false;
            wchar_t c = m_text[m_pos];
            if (c == L'{') return ParseObject(out);
            if (c == L'[') return ParseArray(out);
            if (c == L'"') {
                out.type = JsonValue::String;
                return ParseString(out.s);
            }
            if (Match(L"true")) { out.type = JsonValue::Bool; out.b = true; return true; }
            if (Match(L"false")) { out.type = JsonValue::Bool; out.b = false; return true; }
            if (Match(L"null")) { out.type = JsonValue::Null; return true; }
            return ParseNumber(out);
        }

        bool ParseNumber(JsonValue& out) {
            size_t start = m_pos;
            while (m_pos < m_text.size() && (iswdigit(m_text[m_pos]) || m_text[m_pos] == L'-' || m_text[m_pos] == L'+' ||
                                             m_text[m_pos] == L'.' || m_text[m_pos] == L'e' || m_text[m_pos] == L'E')) {
                ++m_pos;
            }
            if (m_pos == start) return false;
            out.type = JsonValue::Number;
            out.n = _wtof(m_text.substr(start, m_pos - start).c_str());
            return true;
        }

        bool ParseString(std::wstring& out) {
            ++m_pos;
            out.clear();
            while (m_pos < m_text.size()) {
                wchar_t c = m_text[m_pos++];
                if (c == L'"') return true;
                if (c != L'\\') {
                    out += c;
                    continue;
                }
                if (m_pos >= m_text.size()) return false;
                wchar_t e = m_text[m_pos++];
                switch (e) {
                case L'"': out += L'"'; break;
                case L'\\': out += L'\\'; break;
                case L'/': out += L'/'; break;
                case L'b': out += L'\b'; break;
                case L'f': out += L'\f'; break;
                case L'n': out += L'\n'; break;
                case L'r': out += L'\r'; break;
                case L't': out += L'\t'; break;
                case L'u': {
                    if (m_pos + 4 > m_text.size()) return false;
                    out += static_cast<wchar_t>(wcstoul(m_text.substr(m_pos, 4).c_str(), NULL, 16));
                    m_pos += 4;
                    break;
                }
                default: return false;
                }
            }
            return false;
        }

        bool ParseArray(JsonValue& out) {
            out.type = JsonValue::Array;
            ++m_pos;
            SkipSpace();
            if (m_pos < m_text.size() && m_text[m_pos] == L']') { ++m_pos; return true; }
            for (;;) {
                JsonValue item;
                SkipSpace();
                if (!ParseValue(item)) return false;
                out.items.push_back(std::move(item));
                SkipSpace();
                if (m_pos >= m_text.size()) return false;
                if (m_text[m_pos] == L',') { ++m_pos; continue; }
                if (m_text[m_pos] == L']') { ++m_pos; return true; }
                return false;
            }
        }

        bool ParseObject(JsonValue& out) {
            out.type = JsonValue::Object;
            ++m_pos;
            SkipSpace();
            if (m_pos < m_text.size() && m_text[m_pos] == L'}') { ++m_pos; return true; }
            for (;;) {
                SkipSpace();
                if (m_pos >= m_text.size() || m_text[m_pos] != L'"') return false;
                std::wstring key;
                if (!ParseString(key)) return false;
                SkipSpace();
                if (m_pos >= m_text.size() || m_text[m_pos] != L':') return false;
                ++m_pos;
                SkipSpace();
                JsonValue value;
                if (!ParseValue(value)) return false;
                out.members.emplace_back(key, std::move(value));
                SkipSpace();
                if (m_pos >= m_text.size()) return false;
                if (m_text[m_pos] == L',') { ++m_pos; continue; }
                if (m_text[m_pos] == L'}') { ++m_pos; return true; }
                return false;
            }
        }
    };

    std::wstring JsonEscape(const std::wstring& s) {
        std::wstring out;
        for (wchar_t c : s) {
            switch (c) {
            case L'"': out += L"\\\""; break;
            case L'\\': out += L"\\\\"; break;
            case L'\n': out += L"\\n"; break;
            case L'\r': out += L"\\r"; break;
            case L'\t': out += L"\\t"; break;
            default:
                if (c < 0x20) {
                    wchar_t buf[8];
                    swprintf_s(buf, L"\\u%04x", static_cast<unsigned>(c));
                    out += buf;
                } else {
                    out += c;
                }
            }
        }
        return out;
    }

    std::wstring SerializeTemplates(const std::vector<EncoderTemplate>& templates) {
        std::wstring out = L"{\n  \"version\": 1,\n  \"templates\": [";
        bool first = true;
        for (const auto& t : templates) {
            if (t.builtin) continue;
            const EncoderConfig& c = t.settings;
            wchar_t dwa[64];
            swprintf_s(dwa, L"%.2f", c.dwa_level);
            out += first ? L"\n" : L",\n";
            first = false;
            out += L"    {\n";
            out += L"      \"name\": \"" + JsonEscape(t.name) + L"\",\n";
            out += L"      \"format\": \"" + JsonEscape(c.format) + L"\",\n";
            out += std::wstring(L"      \"alpha_enabled\": ") + (c.alpha_enabled ? L"true" : L"false") + L",\n";
            out += L"      \"alpha_format\": \"" + JsonEscape(c.alpha_format) + L"\",\n";
            out += L"      \"backend\": \"" + JsonEscape(c.backend) + L"\",\n";
            out += L"      \"bitrate_mode\": \"" + JsonEscape(c.bitrate_mode) + L"\",\n";
            out += L"      \"bitrate_mbps\": " + std::to_wstring(c.bitrate_mbps) + L",\n";
            out += std::wstring(L"      \"audio_enabled\": ") + (c.audio_enabled ? L"true" : L"false") + L",\n";
            out += L"      \"bit_depth\": " + std::to_wstring(c.bit_depth) + L",\n";
            out += L"      \"chroma\": \"" + JsonEscape(c.chroma) + L"\",\n";
            out += L"      \"colorspace\": \"" + JsonEscape(c.colorspace) + L"\",\n";
            out += L"      \"color_range\": \"" + JsonEscape(c.color_range) + L"\",\n";
            out += std::wstring(L"      \"keyframe_enabled\": ") + (c.keyframe_enabled ? L"true" : L"false") + L",\n";
            out += L"      \"keyframe_distance\": " + std::to_wstring(c.keyframe_distance) + L",\n";
            out += L"      \"compression_level\": " + std::to_wstring(c.compression_level) + L",\n";
            out += L"      \"exr_compression\": \"" + JsonEscape(c.exr_compression) + L"\",\n";
            out += std::wstring(L"      \"dwa_level\": ") + dwa + L"\n";
            out += L"    }";
        }
        out += first ? L"]\n}\n" : L"\n  ]\n}\n";
        return out;
    }

    bool ReadTextFile(const std::wstring& path, std::wstring& out) {
        HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
        if (h == INVALID_HANDLE_VALUE) return false;
        LARGE_INTEGER size;
        if (!GetFileSizeEx(h, &size) || size.QuadPart > 16 * 1024 * 1024) {
            CloseHandle(h);
            return false;
        }
        std::string bytes(static_cast<size_t>(size.QuadPart), '\0');
        DWORD read = 0;
        bool ok = bytes.empty() || (ReadFile(h, &bytes[0], static_cast<DWORD>(bytes.size()), &read, NULL) && read == bytes.size());
        CloseHandle(h);
        if (!ok) return false;
        if (bytes.size() >= 3 && static_cast<unsigned char>(bytes[0]) == 0xEF && static_cast<unsigned char>(bytes[1]) == 0xBB &&
            static_cast<unsigned char>(bytes[2]) == 0xBF) {
            bytes.erase(0, 3);
        }
        out = Utf8ToWideLocal(bytes);
        return true;
    }

    bool WriteTextFile(const std::wstring& path, const std::wstring& text) {
        std::string bytes = winutil::WideToUtf8(text);
        std::wstring temp = path + L".tmp";
        HANDLE h = CreateFileW(temp.c_str(), GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
        if (h == INVALID_HANDLE_VALUE) return false;
        DWORD written = 0;
        bool ok = bytes.empty() || (WriteFile(h, bytes.data(), static_cast<DWORD>(bytes.size()), &written, NULL) && written == bytes.size());
        CloseHandle(h);
        if (!ok) {
            DeleteFileW(temp.c_str());
            return false;
        }
        if (!MoveFileExW(temp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING)) {
            DeleteFileW(temp.c_str());
            return false;
        }
        return true;
    }

    bool ParseTemplates(const std::wstring& text, std::vector<EncoderTemplate>& out) {
        JsonValue root;
        JsonParser parser(text);
        if (!parser.Parse(root) || root.type != JsonValue::Object) return false;
        const JsonValue* list = root.Get(L"templates");
        if (!list || list->type != JsonValue::Array) return false;
        for (const auto& item : list->items) {
            if (item.type != JsonValue::Object) continue;
            const JsonValue* name = item.Get(L"name");
            if (!name || name->type != JsonValue::String || name->s.empty()) continue;
            EncoderTemplate t;
            t.name = name->s;
            t.id = UserTemplateId(t.name);
            EncoderConfig& c = t.settings;
            auto str = [&](const wchar_t* key, std::wstring& target) {
                const JsonValue* v = item.Get(key);
                if (v && v->type == JsonValue::String) target = v->s;
            };
            auto num = [&](const wchar_t* key, int& target) {
                const JsonValue* v = item.Get(key);
                if (v && v->type == JsonValue::Number) target = static_cast<int>(v->n);
            };
            auto flag = [&](const wchar_t* key, bool& target) {
                const JsonValue* v = item.Get(key);
                if (v && v->type == JsonValue::Bool) target = v->b;
            };
            str(L"format", c.format);
            flag(L"alpha_enabled", c.alpha_enabled);
            str(L"alpha_format", c.alpha_format);
            str(L"backend", c.backend);
            str(L"bitrate_mode", c.bitrate_mode);
            num(L"bitrate_mbps", c.bitrate_mbps);
            flag(L"audio_enabled", c.audio_enabled);
            num(L"bit_depth", c.bit_depth);
            str(L"chroma", c.chroma);
            str(L"colorspace", c.colorspace);
            str(L"color_range", c.color_range);
            flag(L"keyframe_enabled", c.keyframe_enabled);
            num(L"keyframe_distance", c.keyframe_distance);
            num(L"compression_level", c.compression_level);
            str(L"exr_compression", c.exr_compression);
            const JsonValue* dwa = item.Get(L"dwa_level");
            if (dwa && dwa->type == JsonValue::Number) c.dwa_level = dwa->n;
            c.ValidateAndCorrect();
            bool duplicate = false;
            for (auto& existing : out) {
                if (existing.name == t.name) {
                    existing = t;
                    duplicate = true;
                    break;
                }
            }
            if (!duplicate) out.push_back(t);
        }
        return true;
    }

    const wchar_t* FormatLabel(const std::wstring& key, bool english) {
        if (key == L"h264") return L"H.264 (.mp4)";
        if (key == L"hevc") return L"H.265 HEVC (.mp4)";
        if (key == L"av1") return L"AV1 (.mp4)";
        if (key == L"av1webm") return L"AV1 (.webm)";
        if (key == L"vp9") return L"VP9 (.webm)";
        if (key == L"prores422") return L"Apple ProRes 422 (.mov)";
        if (key == L"prores422hq") return L"Apple ProRes 422 HQ (.mov)";
        if (key == L"prores4444") return L"Apple ProRes 4444 (.mov)";
        if (key == L"prores4444xq") return L"Apple ProRes 4444 XQ (.mov)";
        if (key == L"jpg") return english ? L"JPEG Sequence (.jpg)" : L"JPEG シーケンス (.jpg)";
        if (key == L"png") return english ? L"PNG Sequence (.png)" : L"PNG シーケンス (.png)";
        if (key == L"exr") return english ? L"OpenEXR Sequence (.exr)" : L"OpenEXR シーケンス (.exr)";
        return L"";
    }

    const wchar_t* ExrCompressionLabel(const std::wstring& key) {
        if (key == L"none") return L"None";
        if (key == L"rle") return L"RLE";
        if (key == L"zips") return L"Zip";
        if (key == L"zip") return L"Zip16";
        if (key == L"piz") return L"Piz";
        if (key == L"pxr24") return L"PXR24";
        if (key == L"b44") return L"B44";
        if (key == L"b44a") return L"B44A";
        if (key == L"dwaa") return L"DWAA";
        if (key == L"dwab") return L"DWAB";
        return L"";
    }

    bool IsInterFrame(const EncoderConfig& c) {
        std::wstring f = c.EffectiveFormat();
        return !c.alpha_enabled && (f == L"h264" || f == L"hevc" || f == L"av1" || f == L"av1webm" || f == L"vp9");
    }
}

std::wstring UserTemplateId(const std::wstring& name) {
    return L"user:" + name;
}

std::vector<EncoderTemplate> GetBuiltinTemplates() {
    std::vector<EncoderTemplate> list;

    EncoderTemplate share;
    share.id = kBuiltinShare;
    share.builtin = true;
    share.settings.format = L"h264";
    share.settings.backend = L"gpu";
    share.settings.bitrate_mode = L"vbr";
    share.settings.bitrate_mbps = 15;
    list.push_back(share);

    EncoderTemplate hq;
    hq.id = kBuiltinHighQuality;
    hq.builtin = true;
    hq.settings.format = L"prores422";
    list.push_back(hq);

    EncoderTemplate hqa;
    hqa.id = kBuiltinHighQualityAlpha;
    hqa.builtin = true;
    hqa.settings.alpha_enabled = true;
    hqa.settings.alpha_format = L"prores4444";
    list.push_back(hqa);

    EncoderTemplate seq;
    seq.id = kBuiltinSequence;
    seq.builtin = true;
    seq.settings.format = L"png";
    seq.settings.compression_level = 5;
    list.push_back(seq);

    for (auto& t : list) t.settings.ValidateAndCorrect();
    return list;
}

std::vector<EncoderTemplate> LoadUserTemplates() {
    std::vector<EncoderTemplate> list;
    std::wstring text;
    if (ReadTextFile(TemplatesPath(), text)) {
        ParseTemplates(text, list);
    }
    return list;
}

bool SaveUserTemplates(const std::vector<EncoderTemplate>& templates) {
    return WriteTextFile(TemplatesPath(), SerializeTemplates(templates));
}

std::vector<EncoderTemplate> GetAllTemplates() {
    std::vector<EncoderTemplate> list = GetBuiltinTemplates();
    std::vector<EncoderTemplate> user = LoadUserTemplates();
    list.insert(list.end(), user.begin(), user.end());
    return list;
}

bool ExportTemplates(const std::wstring& path, const std::vector<EncoderTemplate>& templates) {
    return WriteTextFile(path, SerializeTemplates(templates));
}

bool ImportTemplates(const std::wstring& path, std::vector<EncoderTemplate>& out) {
    std::wstring text;
    if (!ReadTextFile(path, text)) return false;
    return ParseTemplates(text, out);
}

std::wstring TemplateDisplayName(const EncoderTemplate& t, bool english) {
    if (!t.builtin) return t.name;
    if (t.id == kBuiltinShare) return english ? L"H.264 - Video Sharing" : L"H.264 - 動画投稿向け";
    if (t.id == kBuiltinHighQuality) return english ? L"High Quality" : L"高品質";
    if (t.id == kBuiltinHighQualityAlpha) return english ? L"High Quality with Alpha" : L"アルファ付き高品質";
    if (t.id == kBuiltinSequence) return english ? L"Image Sequence (Lossless)" : L"画像シーケンス（ロスレス）";
    return t.id;
}

std::wstring GetDefaultTemplateId() {
    wchar_t buf[1024] = {};
    GetPrivateProfileStringW(L"templates", L"default", kBuiltinShare, buf, 1024, EncoderConfig::GetDefaultIniPath().c_str());
    return buf;
}

void SetDefaultTemplateId(const std::wstring& id) {
    WritePrivateProfileStringW(L"templates", L"default", id.c_str(), EncoderConfig::GetDefaultIniPath().c_str());
}

const EncoderTemplate* FindTemplate(const std::vector<EncoderTemplate>& templates, const std::wstring& id) {
    for (const auto& t : templates) {
        if (t.id == id) return &t;
    }
    return nullptr;
}

void ApplyTemplate(EncoderConfig& target, const EncoderConfig& source) {
    target.format = source.format;
    target.alpha_enabled = source.alpha_enabled;
    target.alpha_format = source.alpha_format;
    target.backend = source.backend;
    target.bitrate_mode = source.bitrate_mode;
    target.bitrate_mbps = source.bitrate_mbps;
    target.audio_enabled = source.audio_enabled;
    target.bit_depth = source.bit_depth;
    target.chroma = source.chroma;
    target.colorspace = source.colorspace;
    target.color_range = source.color_range;
    target.keyframe_enabled = source.keyframe_enabled;
    target.keyframe_distance = source.keyframe_distance;
    target.compression_level = source.compression_level;
    target.exr_compression = source.exr_compression;
    target.dwa_level = source.dwa_level;
    target.ValidateAndCorrect();
}

bool TemplateMatches(const EncoderConfig& current, const EncoderConfig& source) {
    EncoderConfig a = current;
    EncoderConfig b = source;
    a.ValidateAndCorrect();
    b.ValidateAndCorrect();
    if (a.alpha_enabled != b.alpha_enabled || a.EffectiveFormat() != b.EffectiveFormat()) return false;
    std::wstring f = a.EffectiveFormat();
    if (!a.IsImageSequence() && a.audio_enabled != b.audio_enabled) return false;
    if (a.UsesYuv() && (a.colorspace != b.colorspace || a.color_range != b.color_range)) return false;
    if (a.UsesBitrate()) {
        if (a.bitrate_mode != b.bitrate_mode || a.bitrate_mbps != b.bitrate_mbps) return false;
        if (a.keyframe_enabled != b.keyframe_enabled) return false;
        if (a.keyframe_enabled && a.keyframe_distance != b.keyframe_distance) return false;
    }
    if (a.UsesHardwareBackend() && a.backend != b.backend) return false;
    if (IsInterFrame(a)) {
        if (a.bit_depth != b.bit_depth) return false;
        if (f != L"av1" && f != L"av1webm" && a.chroma != b.chroma) return false;
    }
    if (f == L"png" && a.compression_level != b.compression_level) return false;
    if (f == L"exr") {
        if (a.exr_compression != b.exr_compression) return false;
        bool dwa = a.exr_compression == L"dwaa" || a.exr_compression == L"dwab";
        if (dwa && a.dwa_level != b.dwa_level) return false;
    }
    return true;
}

void ApplyDefaultTemplate(EncoderConfig& cfg) {
    std::vector<EncoderTemplate> all = GetAllTemplates();
    const EncoderTemplate* t = FindTemplate(all, GetDefaultTemplateId());
    if (!t) t = FindTemplate(all, kBuiltinShare);
    if (t) ApplyTemplate(cfg, t->settings);
}

std::wstring DescribeTemplate(const EncoderConfig& source, bool english) {
    EncoderConfig c = source;
    c.ValidateAndCorrect();
    std::wstring f = c.EffectiveFormat();
    std::wstring out;
    out += (english ? L"Format: " : L"形式: ") + std::wstring(FormatLabel(f, english));
    if (c.alpha_enabled) out += english ? L" (Alpha)" : L"（アルファ付き）";
    out += L"\r\n";
    if (c.UsesHardwareBackend()) {
        out += (english ? L"Performance: " : L"パフォーマンス: ") + std::wstring(c.backend == L"cpu" ? L"CPU" : L"GPU") + L"\r\n";
    }
    if (c.UsesBitrate()) {
        out += english ? L"Bitrate: " : L"ビットレート: ";
        out += c.bitrate_mode == L"cbr" ? L"CBR" : (english ? L"VBR, 1 pass" : L"VBR、1 パス");
        out += L", " + std::to_wstring(c.bitrate_mbps) + L" Mbps\r\n";
        out += english ? L"Keyframe distance: " : L"キーフレーム間の距離: ";
        out += c.keyframe_enabled ? std::to_wstring(c.keyframe_distance) : std::wstring(english ? L"Auto" : L"自動");
        out += L"\r\n";
    }
    if (c.UsesYuv()) {
        out += english ? L"Color: " : L"色: ";
        out += c.colorspace == L"bt601" ? L"BT.601" : L"BT.709";
        out += c.color_range == L"pc" ? L" / PC" : L" / TV";
        if (IsInterFrame(c)) {
            out += L" / " + std::to_wstring(c.bit_depth) + L" bit";
            if (f != L"av1" && f != L"av1webm") {
                out += c.chroma == L"yuv444p" ? L" / 4:4:4" : (c.chroma == L"yuv422p" ? L" / 4:2:2" : L" / 4:2:0");
            }
        }
        out += L"\r\n";
    }
    if (f == L"png") {
        out += (english ? L"Compression level: " : L"圧縮レベル: ") + std::to_wstring(c.compression_level) + L"\r\n";
    }
    if (f == L"exr") {
        out += (english ? L"Compression: " : L"圧縮: ") + std::wstring(ExrCompressionLabel(c.exr_compression));
        if (c.exr_compression == L"dwaa" || c.exr_compression == L"dwab") {
            wchar_t dwa[64];
            swprintf_s(dwa, L" (%.2f)", c.dwa_level);
            out += dwa;
        }
        out += L"\r\n";
    }
    if (!c.IsImageSequence()) {
        out += (english ? L"Audio: " : L"音声: ") + std::wstring(c.audio_enabled ? (english ? L"On" : L"あり") : (english ? L"Off" : L"なし"));
        out += L"\r\n";
    }
    return out;
}
