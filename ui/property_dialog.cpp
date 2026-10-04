#include "property_dialog.h"
#include "resource.h"
#include "../encoder/encoder_controller.h"
#include "../config/templates.h"
#include "template_manager.h"

#include <commctrl.h>
#include <uxtheme.h>
#include <shellapi.h>
#include <algorithm>
#include <cwchar>
#include <vector>
#include <string>

extern HINSTANCE g_hInst;

class CThemeActivationContext {
public:
    CThemeActivationContext() : m_hActCtx(INVALID_HANDLE_VALUE), m_cookie(0) {
        wchar_t modulePath[MAX_PATH] = {};
        if (GetModuleFileNameW(g_hInst, modulePath, MAX_PATH) > 0) {
            ACTCTXW actCtx = { sizeof(ACTCTXW) };
            actCtx.dwFlags = ACTCTX_FLAG_RESOURCE_NAME_VALID | ACTCTX_FLAG_HMODULE_VALID;
            actCtx.lpResourceName = MAKEINTRESOURCEW(2);
            actCtx.hModule = g_hInst;
            actCtx.lpSource = modulePath;
            m_hActCtx = CreateActCtxW(&actCtx);
            if (m_hActCtx != INVALID_HANDLE_VALUE) {
                ActivateActCtx(m_hActCtx, &m_cookie);
            }
        }
    }
    ~CThemeActivationContext() {
        if (m_hActCtx != INVALID_HANDLE_VALUE) {
            DeactivateActCtx(0, m_cookie);
            ReleaseActCtx(m_hActCtx);
        }
    }
private:
    HANDLE m_hActCtx;
    ULONG_PTR m_cookie;
};

namespace {
    const UINT kLanguageChangedMessage = WM_APP + 1;
    const LPARAM kCustomItem = 100000;
    const LPARAM kCreateItem = 100001;

    enum class UILanguage {
        Japanese = 1,
        English = 2
    };

    UILanguage ResolveLanguage(int ui_language) {
        EncoderConfig probe;
        probe.ui_language = ui_language;
        return probe.ResolvedLanguage() == 2 ? UILanguage::English : UILanguage::Japanese;
    }

    struct DialogState {
        EncoderConfig* config = nullptr;
        int activeTab = 0;
        bool initializing = true;
        bool templateMode = false;
        std::wstring* templateName = nullptr;
        std::vector<std::wstring> reservedNames;
        std::vector<EncoderTemplate> templates;
        UILanguage lang = UILanguage::Japanese;
    };


    enum BackendItemData {
        BACKEND_GPU = 0,
        BACKEND_CPU = 1
    };

    const int kBasicControls[] = {
        IDC_STATIC_TEMPLATE, IDC_COMBO_TEMPLATE, IDC_EDIT_TEMPLATE_NAME,
        IDC_STATIC_FORMAT, IDC_COMBO_FORMAT,
        IDC_CHECK_ALPHA, IDC_COMBO_ALPHA_FORMAT,
        IDC_STATIC_BACKEND, IDC_COMBO_BACKEND,
        IDC_STATIC_BITRATE_MODE, IDC_RADIO_CBR, IDC_RADIO_VBR,
        IDC_STATIC_BITRATE, IDC_EDIT_BITRATE, IDC_SPIN_BITRATE,
        IDC_CHECK_AUDIO
    };

    const int kAdvancedControls[] = {
        IDC_STATIC_BIT_DEPTH, IDC_COMBO_BIT_DEPTH,
        IDC_STATIC_COLORSPACE, IDC_COMBO_COLORSPACE,
        IDC_STATIC_CHROMA, IDC_COMBO_CHROMA,
        IDC_STATIC_COLOR_RANGE, IDC_COMBO_COLOR_RANGE,
        IDC_CHECK_KEYFRAME, IDC_EDIT_KEYFRAME,
        IDC_STATIC_COMPRESSION, IDC_COMBO_COMPRESSION, IDC_STATIC_COMPRESSION_NOTE,
        IDC_STATIC_EXR_COMPRESSION, IDC_COMBO_EXR_COMPRESSION, IDC_STATIC_DWA_LEVEL, IDC_EDIT_DWA_LEVEL
    };

    const int kOtherControls[] = {
        IDC_STATIC_LANGUAGE, IDC_COMBO_LANGUAGE
    };

    const wchar_t* const kVideoFormatKeys[] = { L"h264", L"hevc", L"av1", L"prores422", L"prores422hq", L"vp9", L"av1webm", L"jpg", L"png", L"exr" };
    const size_t kVideoFormatCount = sizeof(kVideoFormatKeys) / sizeof(kVideoFormatKeys[0]);
    const wchar_t* const kAlphaFormatKeys[] = { L"prores4444", L"prores4444xq", L"vp9", L"png", L"exr" };
    const size_t kAlphaFormatCount = sizeof(kAlphaFormatKeys) / sizeof(kAlphaFormatKeys[0]);
    const wchar_t* const kExrCompressionKeys[] = { L"none", L"rle", L"zips", L"zip", L"piz", L"pxr24", L"b44", L"b44a", L"dwaa", L"dwab" };
    const wchar_t* const kExrCompressionLabels[] = { L"None", L"RLE", L"Zip", L"Zip16", L"Piz", L"PXR24", L"B44", L"B44A", L"DWAA", L"DWAB" };
    const size_t kExrCompressionCount = sizeof(kExrCompressionKeys) / sizeof(kExrCompressionKeys[0]);

    int KeyToIndex(const wchar_t* const* keys, size_t count, const std::wstring& key) {
        for (size_t i = 0; i < count; ++i) {
            if (key == keys[i]) return static_cast<int>(i);
        }
        return 0;
    }

    std::wstring IndexToKey(const wchar_t* const* keys, size_t count, int index) {
        if (index < 0 || static_cast<size_t>(index) >= count) return keys[0];
        return keys[index];
    }

    void SetVisibility(HWND hwnd, const int* controls, size_t count, int showCmd) {
        for (size_t i = 0; i < count; ++i) {
            HWND hCtrl = GetDlgItem(hwnd, controls[i]);
            if (hCtrl) {
                ShowWindow(hCtrl, showCmd);
            }
        }
    }

    void UpdateTabVisibility(HWND hwnd, int activeTab) {
        SetVisibility(hwnd, kBasicControls, sizeof(kBasicControls) / sizeof(kBasicControls[0]), activeTab == 0 ? SW_SHOW : SW_HIDE);
        SetVisibility(hwnd, kAdvancedControls, sizeof(kAdvancedControls) / sizeof(kAdvancedControls[0]), activeTab == 1 ? SW_SHOW : SW_HIDE);
        SetVisibility(hwnd, kOtherControls, sizeof(kOtherControls) / sizeof(kOtherControls[0]), activeTab == 2 ? SW_SHOW : SW_HIDE);
        DialogState* state = reinterpret_cast<DialogState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        if (activeTab == 0 && state) {
            ShowWindow(GetDlgItem(hwnd, IDC_COMBO_TEMPLATE), state->templateMode ? SW_HIDE : SW_SHOW);
            ShowWindow(GetDlgItem(hwnd, IDC_EDIT_TEMPLATE_NAME), state->templateMode ? SW_SHOW : SW_HIDE);
        }
    }

    void RepopulateCombo(HWND hDlg, int comboId, const wchar_t* const* items, size_t count) {
        int sel = static_cast<int>(SendDlgItemMessageW(hDlg, comboId, CB_GETCURSEL, 0, 0));
        SendDlgItemMessageW(hDlg, comboId, CB_RESETCONTENT, 0, 0);
        for (size_t i = 0; i < count; ++i) {
            SendDlgItemMessageW(hDlg, comboId, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(items[i]));
        }
        if (sel != CB_ERR && sel < static_cast<int>(count)) {
            SendDlgItemMessageW(hDlg, comboId, CB_SETCURSEL, sel, 0);
        }
    }

    void UpdateDialogLanguage(HWND hwnd, UILanguage lang, bool templateMode) {
        auto tr = [lang](const wchar_t* ja, const wchar_t* en) -> const wchar_t* {
            if (lang == UILanguage::English) return en;
            return ja;
        };

        if (templateMode) {
            SetWindowTextW(hwnd, tr(L"テンプレートの編集", L"Edit Template"));
        } else {
            SetWindowTextW(hwnd, tr(L"MMDirectEncoder 設定", L"MMDirectEncoder Settings"));
        }

        HWND hTab = GetDlgItem(hwnd, IDC_TAB_MAIN);
        TCITEMW tie;
        ZeroMemory(&tie, sizeof(tie));
        tie.mask = TCIF_TEXT;
        tie.pszText = const_cast<LPWSTR>(tr(L"基本設定", L"Basic Settings"));
        TabCtrl_SetItem(hTab, 0, &tie);
        tie.pszText = const_cast<LPWSTR>(tr(L"詳細設定", L"Advanced Settings"));
        TabCtrl_SetItem(hTab, 1, &tie);
        if (!templateMode) {
            tie.pszText = const_cast<LPWSTR>(tr(L"その他の設定", L"Other Settings"));
            TabCtrl_SetItem(hTab, 2, &tie);
        }

        SetDlgItemTextW(hwnd, IDC_STATIC_TEMPLATE, templateMode ? tr(L"設定名", L"Name") : tr(L"テンプレート", L"Template"));
        SetDlgItemTextW(hwnd, IDC_STATIC_FORMAT, tr(L"形式 (コーデック)", L"Format (Codec)"));
        SetDlgItemTextW(hwnd, IDC_STATIC_BACKEND, tr(L"パフォーマンス", L"Performance"));
        SetDlgItemTextW(hwnd, IDC_STATIC_BITRATE_MODE, tr(L"ビットレートエンコーディング", L"Bitrate Encoding"));
        SetDlgItemTextW(hwnd, IDC_RADIO_CBR, L"CBR");
        SetDlgItemTextW(hwnd, IDC_RADIO_VBR, tr(L"VBR、1 パス", L"VBR, 1 Pass"));
        SetDlgItemTextW(hwnd, IDC_STATIC_BITRATE, tr(L"ターゲットビットレート (Mbps)", L"Target Bitrate (Mbps)"));
        SetDlgItemTextW(hwnd, IDC_CHECK_ALPHA, tr(L"透過 (アルファ)", L"Alpha Output"));
        SetDlgItemTextW(hwnd, IDC_CHECK_AUDIO, tr(L"音声出力", L"Audio Output"));

        SetDlgItemTextW(hwnd, IDC_STATIC_BIT_DEPTH, tr(L"ビット深度", L"Bit Depth"));
        SetDlgItemTextW(hwnd, IDC_STATIC_COLORSPACE, tr(L"色空間", L"Color Space"));
        SetDlgItemTextW(hwnd, IDC_STATIC_CHROMA, tr(L"クロマサンプリング", L"Chroma"));
        SetDlgItemTextW(hwnd, IDC_STATIC_COLOR_RANGE, tr(L"出力レンジ", L"Color Range"));
        SetDlgItemTextW(hwnd, IDC_CHECK_KEYFRAME, tr(L"キーフレーム間の距離", L"Keyframe Distance"));
        SetDlgItemTextW(hwnd, IDC_STATIC_COMPRESSION, tr(L"圧縮レベル", L"Compression Level"));
        SetDlgItemTextW(hwnd, IDC_STATIC_COMPRESSION_NOTE, tr(L"品質は変わりません。", L"Quality does not change."));
        SetDlgItemTextW(hwnd, IDC_STATIC_EXR_COMPRESSION, tr(L"EXR 圧縮", L"EXR Compression"));
        SetDlgItemTextW(hwnd, IDC_STATIC_DWA_LEVEL, tr(L"DWA 圧縮レベル", L"DWA Level"));

        SetDlgItemTextW(hwnd, IDC_STATIC_LANGUAGE, tr(L"表示言語", L"Language"));

        SetDlgItemTextW(hwnd, IDC_BUTTON_TEST, tr(L"エンコーダーテスト", L"Encoder Test"));
        SetDlgItemTextW(hwnd, IDC_BUTTON_OPEN_LOG, tr(L"ログを開く", L"Open Log"));
        SetDlgItemTextW(hwnd, IDOK, tr(L"OK", L"OK"));
        SetDlgItemTextW(hwnd, IDCANCEL, tr(L"キャンセル", L"Cancel"));

        const wchar_t* formatsJa[] = { L"H.264 (.mp4)", L"H.265 HEVC (.mp4)", L"AV1 (.mp4)", L"Apple ProRes 422 (.mov)", L"Apple ProRes 422 HQ (.mov)", L"VP9 (.webm)", L"AV1 (.webm)", L"JPEG シーケンス (.jpg)", L"PNG シーケンス (.png)", L"OpenEXR シーケンス (.exr)" };
        const wchar_t* formatsEn[] = { L"H.264 (.mp4)", L"H.265 HEVC (.mp4)", L"AV1 (.mp4)", L"Apple ProRes 422 (.mov)", L"Apple ProRes 422 HQ (.mov)", L"VP9 (.webm)", L"AV1 (.webm)", L"JPEG Sequence (.jpg)", L"PNG Sequence (.png)", L"OpenEXR Sequence (.exr)" };
        RepopulateCombo(hwnd, IDC_COMBO_FORMAT, (lang == UILanguage::English ? formatsEn : formatsJa), kVideoFormatCount);

        int curBkIdx = static_cast<int>(SendDlgItemMessageW(hwnd, IDC_COMBO_BACKEND, CB_GETCURSEL, 0, 0));
        SendDlgItemMessageW(hwnd, IDC_COMBO_BACKEND, CB_RESETCONTENT, 0, 0);
        SendDlgItemMessageW(hwnd, IDC_COMBO_BACKEND, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"GPU"));
        SendDlgItemMessageW(hwnd, IDC_COMBO_BACKEND, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"CPU"));
        SendDlgItemMessageW(hwnd, IDC_COMBO_BACKEND, CB_SETCURSEL, curBkIdx == BACKEND_CPU ? BACKEND_CPU : BACKEND_GPU, 0);

        const wchar_t* alphaFormatsJa[] = { L"Apple ProRes 4444 (.mov)", L"Apple ProRes 4444 XQ (.mov)", L"VP9 (.webm)", L"PNG シーケンス (.png)", L"OpenEXR シーケンス (.exr)" };
        const wchar_t* alphaFormatsEn[] = { L"Apple ProRes 4444 (.mov)", L"Apple ProRes 4444 XQ (.mov)", L"VP9 (.webm)", L"PNG Sequence (.png)", L"OpenEXR Sequence (.exr)" };
        RepopulateCombo(hwnd, IDC_COMBO_ALPHA_FORMAT, (lang == UILanguage::English ? alphaFormatsEn : alphaFormatsJa), kAlphaFormatCount);

        const wchar_t* levelsJa[] = { L"0: 最速", L"1", L"2", L"3", L"4", L"5: 標準", L"6", L"7", L"8", L"9: 最小" };
        const wchar_t* levelsEn[] = { L"0: Fastest", L"1", L"2", L"3", L"4", L"5: Standard", L"6", L"7", L"8", L"9: Smallest" };
        RepopulateCombo(hwnd, IDC_COMBO_COMPRESSION, (lang == UILanguage::English ? levelsEn : levelsJa), 10);

        RepopulateCombo(hwnd, IDC_COMBO_EXR_COMPRESSION, kExrCompressionLabels, kExrCompressionCount);

        const wchar_t* depths[] = { L"8 bit", L"10 bit" };
        RepopulateCombo(hwnd, IDC_COMBO_BIT_DEPTH, depths, 2);

        const wchar_t* chromas[] = { L"4:2:0", L"4:2:2", L"4:4:4" };
        RepopulateCombo(hwnd, IDC_COMBO_CHROMA, chromas, 3);

        const wchar_t* spacesJa[] = { L"BT.709 (標準HD)", L"BT.601 (SD)" };
        const wchar_t* spacesEn[] = { L"BT.709 (Standard HD)", L"BT.601 (SD)" };
        RepopulateCombo(hwnd, IDC_COMBO_COLORSPACE, (lang == UILanguage::English ? spacesEn : spacesJa), 2);

        const wchar_t* ranges[] = { L"TV (Limited)", L"PC (Full)" };
        RepopulateCombo(hwnd, IDC_COMBO_COLOR_RANGE, ranges, 2);

        const wchar_t* langs[] = { tr(L"自動 (System)", L"Auto (System)"), L"日本語", L"English" };
        if (SendDlgItemMessageW(hwnd, IDC_COMBO_LANGUAGE, CB_GETCOUNT, 0, 0) != 3) {
            RepopulateCombo(hwnd, IDC_COMBO_LANGUAGE, langs, 3);
        } else {
            int langSel = static_cast<int>(SendDlgItemMessageW(hwnd, IDC_COMBO_LANGUAGE, CB_GETCURSEL, 0, 0));
            SendDlgItemMessageW(hwnd, IDC_COMBO_LANGUAGE, CB_DELETESTRING, 0, 0);
            SendDlgItemMessageW(hwnd, IDC_COMBO_LANGUAGE, CB_INSERTSTRING, 0, reinterpret_cast<LPARAM>(langs[0]));
            SendDlgItemMessageW(hwnd, IDC_COMBO_LANGUAGE, CB_SETCURSEL, langSel, 0);
        }
    }

    void ReadConfigFromUI(HWND hwnd, EncoderConfig& cfg) {
        cfg.format = IndexToKey(kVideoFormatKeys, kVideoFormatCount, static_cast<int>(SendDlgItemMessageW(hwnd, IDC_COMBO_FORMAT, CB_GETCURSEL, 0, 0)));
        cfg.backend = SendDlgItemMessageW(hwnd, IDC_COMBO_BACKEND, CB_GETCURSEL, 0, 0) == BACKEND_CPU ? L"cpu" : L"gpu";
        cfg.bitrate_mode = IsDlgButtonChecked(hwnd, IDC_RADIO_CBR) == BST_CHECKED ? L"cbr" : L"vbr";
        cfg.bitrate_mbps = static_cast<int>(GetDlgItemInt(hwnd, IDC_EDIT_BITRATE, NULL, FALSE));

        cfg.audio_enabled = IsDlgButtonChecked(hwnd, IDC_CHECK_AUDIO) == BST_CHECKED;
        cfg.alpha_enabled = IsDlgButtonChecked(hwnd, IDC_CHECK_ALPHA) == BST_CHECKED;
        cfg.alpha_format = IndexToKey(kAlphaFormatKeys, kAlphaFormatCount, static_cast<int>(SendDlgItemMessageW(hwnd, IDC_COMBO_ALPHA_FORMAT, CB_GETCURSEL, 0, 0)));

        cfg.bit_depth = SendDlgItemMessageW(hwnd, IDC_COMBO_BIT_DEPTH, CB_GETCURSEL, 0, 0) == 1 ? 10 : 8;

        int chIdx = static_cast<int>(SendDlgItemMessageW(hwnd, IDC_COMBO_CHROMA, CB_GETCURSEL, 0, 0));
        cfg.chroma = chIdx == 1 ? L"yuv422p" : (chIdx == 2 ? L"yuv444p" : L"yuv420p");
        cfg.colorspace = SendDlgItemMessageW(hwnd, IDC_COMBO_COLORSPACE, CB_GETCURSEL, 0, 0) == 1 ? L"bt601" : L"bt709";
        cfg.color_range = SendDlgItemMessageW(hwnd, IDC_COMBO_COLOR_RANGE, CB_GETCURSEL, 0, 0) == 1 ? L"pc" : L"tv";

        cfg.keyframe_enabled = IsDlgButtonChecked(hwnd, IDC_CHECK_KEYFRAME) == BST_CHECKED;
        cfg.keyframe_distance = static_cast<int>(GetDlgItemInt(hwnd, IDC_EDIT_KEYFRAME, NULL, FALSE));
        int levelSel = static_cast<int>(SendDlgItemMessageW(hwnd, IDC_COMBO_COMPRESSION, CB_GETCURSEL, 0, 0));
        if (levelSel >= 0) cfg.compression_level = levelSel;
        cfg.exr_compression = IndexToKey(kExrCompressionKeys, kExrCompressionCount, static_cast<int>(SendDlgItemMessageW(hwnd, IDC_COMBO_EXR_COMPRESSION, CB_GETCURSEL, 0, 0)));
        wchar_t dwa[64] = {};
        GetDlgItemTextW(hwnd, IDC_EDIT_DWA_LEVEL, dwa, 64);
        cfg.dwa_level = _wtof(dwa);

        int langSel = static_cast<int>(SendDlgItemMessageW(hwnd, IDC_COMBO_LANGUAGE, CB_GETCURSEL, 0, 0));
        if (langSel >= 0) cfg.ui_language = langSel;
    }

    void UpdateControlsState(HWND hwnd) {
        EncoderConfig cfg;
        ReadConfigFromUI(hwnd, cfg);
        cfg.ValidateAndCorrect();

        bool isAlpha = cfg.alpha_enabled;
        std::wstring fmt = cfg.EffectiveFormat();
        bool interFrame = !isAlpha && (fmt == L"h264" || fmt == L"hevc" || fmt == L"av1" || fmt == L"av1webm" || fmt == L"vp9");
        bool interFrameAlpha = isAlpha && fmt == L"vp9";
        bool bitrate = cfg.UsesBitrate();
        bool dwa = cfg.exr_compression == L"dwaa" || cfg.exr_compression == L"dwab";

        auto enable = [hwnd](int id, bool on) { EnableWindow(GetDlgItem(hwnd, id), on ? TRUE : FALSE); };

        enable(IDC_COMBO_FORMAT, !isAlpha);
        enable(IDC_COMBO_ALPHA_FORMAT, isAlpha);
        enable(IDC_COMBO_BACKEND, cfg.UsesHardwareBackend());
        enable(IDC_RADIO_CBR, bitrate);
        enable(IDC_RADIO_VBR, bitrate);
        enable(IDC_EDIT_BITRATE, bitrate);
        enable(IDC_SPIN_BITRATE, bitrate);
        enable(IDC_CHECK_AUDIO, !cfg.IsImageSequence());

        enable(IDC_COMBO_BIT_DEPTH, interFrame);
        enable(IDC_COMBO_CHROMA, interFrame && fmt != L"av1" && fmt != L"av1webm");
        enable(IDC_COMBO_COLORSPACE, cfg.UsesYuv());
        enable(IDC_COMBO_COLOR_RANGE, cfg.UsesYuv());
        enable(IDC_CHECK_KEYFRAME, interFrame || interFrameAlpha);
        enable(IDC_EDIT_KEYFRAME, (interFrame || interFrameAlpha) && IsDlgButtonChecked(hwnd, IDC_CHECK_KEYFRAME) == BST_CHECKED);
        enable(IDC_COMBO_COMPRESSION, fmt == L"png");
        enable(IDC_STATIC_COMPRESSION_NOTE, fmt == L"png");
        enable(IDC_COMBO_EXR_COMPRESSION, fmt == L"exr");
        enable(IDC_STATIC_DWA_LEVEL, fmt == L"exr" && dwa);
        enable(IDC_EDIT_DWA_LEVEL, fmt == L"exr" && dwa);
    }

    void PopulateUIFromConfig(HWND hwnd, const EncoderConfig& cfg) {
        SendDlgItemMessageW(hwnd, IDC_COMBO_FORMAT, CB_SETCURSEL, KeyToIndex(kVideoFormatKeys, kVideoFormatCount, cfg.format), 0);
        SendDlgItemMessageW(hwnd, IDC_COMBO_BACKEND, CB_SETCURSEL, cfg.backend == L"cpu" ? BACKEND_CPU : BACKEND_GPU, 0);
        CheckRadioButton(hwnd, IDC_RADIO_CBR, IDC_RADIO_VBR, cfg.bitrate_mode == L"cbr" ? IDC_RADIO_CBR : IDC_RADIO_VBR);
        SetDlgItemInt(hwnd, IDC_EDIT_BITRATE, static_cast<UINT>(cfg.bitrate_mbps), FALSE);

        CheckDlgButton(hwnd, IDC_CHECK_AUDIO, cfg.audio_enabled ? BST_CHECKED : BST_UNCHECKED);
        CheckDlgButton(hwnd, IDC_CHECK_ALPHA, cfg.alpha_enabled ? BST_CHECKED : BST_UNCHECKED);
        SendDlgItemMessageW(hwnd, IDC_COMBO_ALPHA_FORMAT, CB_SETCURSEL, KeyToIndex(kAlphaFormatKeys, kAlphaFormatCount, cfg.alpha_format), 0);

        SendDlgItemMessageW(hwnd, IDC_COMBO_BIT_DEPTH, CB_SETCURSEL, cfg.bit_depth == 10 ? 1 : 0, 0);
        int chIdx = 0;
        if (cfg.chroma == L"yuv422p" || cfg.chroma == L"yuv422p10le") chIdx = 1;
        else if (cfg.chroma == L"yuv444p" || cfg.chroma == L"yuv444p10le") chIdx = 2;
        SendDlgItemMessageW(hwnd, IDC_COMBO_CHROMA, CB_SETCURSEL, chIdx, 0);
        SendDlgItemMessageW(hwnd, IDC_COMBO_COLORSPACE, CB_SETCURSEL, cfg.colorspace == L"bt601" ? 1 : 0, 0);
        SendDlgItemMessageW(hwnd, IDC_COMBO_COLOR_RANGE, CB_SETCURSEL, cfg.color_range == L"pc" ? 1 : 0, 0);

        CheckDlgButton(hwnd, IDC_CHECK_KEYFRAME, cfg.keyframe_enabled ? BST_CHECKED : BST_UNCHECKED);
        SetDlgItemInt(hwnd, IDC_EDIT_KEYFRAME, static_cast<UINT>(cfg.keyframe_distance), FALSE);
        SendDlgItemMessageW(hwnd, IDC_COMBO_COMPRESSION, CB_SETCURSEL, static_cast<WPARAM>((std::max)(0, (std::min)(9, cfg.compression_level))), 0);
        SendDlgItemMessageW(hwnd, IDC_COMBO_EXR_COMPRESSION, CB_SETCURSEL, KeyToIndex(kExrCompressionKeys, kExrCompressionCount, cfg.exr_compression), 0);
        wchar_t dwa[64];
        swprintf_s(dwa, L"%.2f", cfg.dwa_level);
        SetDlgItemTextW(hwnd, IDC_EDIT_DWA_LEVEL, dwa);

        SendDlgItemMessageW(hwnd, IDC_COMBO_LANGUAGE, CB_SETCURSEL, cfg.ui_language, 0);
        UpdateControlsState(hwnd);
    }

    void RefreshTemplateCombo(HWND hwnd, DialogState* state) {
        if (!state || state->templateMode) return;
        bool english = state->lang == UILanguage::English;
        EncoderConfig current = *(state->config);
        ReadConfigFromUI(hwnd, current);
        current.ValidateAndCorrect();

        HWND combo = GetDlgItem(hwnd, IDC_COMBO_TEMPLATE);
        SendMessageW(combo, CB_RESETCONTENT, 0, 0);
        int selected = -1;
        for (size_t i = 0; i < state->templates.size(); ++i) {
            std::wstring name = TemplateDisplayName(state->templates[i], english);
            int idx = static_cast<int>(SendMessageW(combo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(name.c_str())));
            SendMessageW(combo, CB_SETITEMDATA, idx, static_cast<LPARAM>(i));
            if (selected < 0 && TemplateMatches(current, state->templates[i].settings)) selected = idx;
        }
        if (selected < 0) {
            selected = static_cast<int>(SendMessageW(combo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(english ? L"Custom" : L"カスタム")));
            SendMessageW(combo, CB_SETITEMDATA, selected, kCustomItem);
        }
        int create = static_cast<int>(SendMessageW(combo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(english ? L"Create Template..." : L"テンプレートを作成...")));
        SendMessageW(combo, CB_SETITEMDATA, create, kCreateItem);
        SendMessageW(combo, CB_SETCURSEL, selected, 0);
    }

    void ApplyLanguage(HWND hwnd, DialogState* state) {
        UpdateDialogLanguage(hwnd, state->lang, state->templateMode);
    }

    INT_PTR CALLBACK DialogProc(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam) {
        DialogState* state = reinterpret_cast<DialogState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));

        switch (uMsg) {
        case WM_INITDIALOG: {
            state = reinterpret_cast<DialogState*>(lParam);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(state));
            EnableThemeDialogTexture(hwnd, ETDT_ENABLETAB);

            HICON hIconSm = reinterpret_cast<HICON>(LoadImageW(g_hInst, MAKEINTRESOURCEW(IDI_APP_ICON), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), LR_SHARED));
            if (hIconSm) {
                SendMessageW(hwnd, WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(hIconSm));
            }
            HICON hIconBig = reinterpret_cast<HICON>(LoadImageW(g_hInst, MAKEINTRESOURCEW(IDI_APP_ICON), IMAGE_ICON, GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON), LR_SHARED));
            if (hIconBig) {
                SendMessageW(hwnd, WM_SETICON, ICON_BIG, reinterpret_cast<LPARAM>(hIconBig));
            }

            HWND hTab = GetDlgItem(hwnd, IDC_TAB_MAIN);
            SetWindowPos(hTab, HWND_BOTTOM, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
            TCITEMW tie;
            ZeroMemory(&tie, sizeof(tie));
            tie.mask = TCIF_TEXT;
            tie.pszText = const_cast<LPWSTR>(L"");
            TabCtrl_InsertItem(hTab, 0, &tie);
            TabCtrl_InsertItem(hTab, 1, &tie);
            if (!state->templateMode) TabCtrl_InsertItem(hTab, 2, &tie);
            if (state->templateMode && state->activeTab > 1) state->activeTab = 0;

            SendDlgItemMessageW(hwnd, IDC_SPIN_BITRATE, UDM_SETRANGE32, 1, 500);
            if (state->templateMode) {
                ShowWindow(GetDlgItem(hwnd, IDC_BUTTON_TEST), SW_HIDE);
                ShowWindow(GetDlgItem(hwnd, IDC_BUTTON_OPEN_LOG), SW_HIDE);
                SetDlgItemTextW(hwnd, IDC_EDIT_TEMPLATE_NAME, state->templateName ? state->templateName->c_str() : L"");
            } else {
                state->templates = GetAllTemplates();
            }

            state->lang = ResolveLanguage(state->config->ui_language);
            ApplyLanguage(hwnd, state);
            PopulateUIFromConfig(hwnd, *(state->config));
            RefreshTemplateCombo(hwnd, state);
            TabCtrl_SetCurSel(hTab, state->activeTab);
            UpdateTabVisibility(hwnd, state->activeTab);
            state->initializing = false;
            return TRUE;
        }

        case WM_NOTIFY: {
            LPNMHDR pnm = reinterpret_cast<LPNMHDR>(lParam);
            if (pnm->idFrom == IDC_TAB_MAIN && pnm->code == TCN_SELCHANGE) {
                HWND hTab = GetDlgItem(hwnd, IDC_TAB_MAIN);
                state->activeTab = TabCtrl_GetCurSel(hTab);
                UpdateTabVisibility(hwnd, state->activeTab);
                return TRUE;
            }
            break;
        }

        case WM_COMMAND: {
            WORD id = LOWORD(wParam);
            WORD code = HIWORD(wParam);

            if (state && !state->initializing) {
                if (id == IDC_COMBO_TEMPLATE && code == CBN_SELCHANGE) {
                    int sel = static_cast<int>(SendDlgItemMessageW(hwnd, IDC_COMBO_TEMPLATE, CB_GETCURSEL, 0, 0));
                    LPARAM data = sel >= 0 ? SendDlgItemMessageW(hwnd, IDC_COMBO_TEMPLATE, CB_GETITEMDATA, sel, 0) : kCustomItem;
                    if (data == kCreateItem) {
                        EncoderConfig current = *(state->config);
                        ReadConfigFromUI(hwnd, current);
                        current.ValidateAndCorrect();
                        ShowTemplateManager(hwnd, current, current.ui_language);
                        state->templates = GetAllTemplates();
                    } else if (data != kCustomItem && data >= 0 && static_cast<size_t>(data) < state->templates.size()) {
                        ReadConfigFromUI(hwnd, *(state->config));
                        ApplyTemplate(*(state->config), state->templates[static_cast<size_t>(data)].settings);
                        state->initializing = true;
                        PopulateUIFromConfig(hwnd, *(state->config));
                        state->initializing = false;
                    }
                    RefreshTemplateCombo(hwnd, state);
                    return TRUE;
                }
                if (code == CBN_SELCHANGE || code == EN_CHANGE || code == BN_CLICKED) {
                    if (id == IDC_COMBO_LANGUAGE) {
                        if (code == CBN_SELCHANGE) PostMessageW(hwnd, kLanguageChangedMessage, 0, 0);
                    } else if (id != IDC_BUTTON_TEST && id != IDC_BUTTON_OPEN_LOG && id != IDOK && id != IDCANCEL && id != IDC_EDIT_TEMPLATE_NAME) {
                        UpdateControlsState(hwnd);
                        RefreshTemplateCombo(hwnd, state);
                    }
                }
            }

            if (id == IDC_BUTTON_TEST) {
                EncoderConfig temp = *(state->config);
                ReadConfigFromUI(hwnd, temp);
                temp.ValidateAndCorrect();
                std::wstring msg;
                bool ok = EncoderController::RunEncoderTest(temp, msg);
                std::wstring testTitle = (state->lang == UILanguage::English) ? L"Encoder Test" : L"エンコーダーテスト";
                MessageBoxW(hwnd, msg.c_str(), testTitle.c_str(), ok ? (MB_OK | MB_ICONINFORMATION) : (MB_OK | MB_ICONWARNING));
                return TRUE;
            }

            if (id == IDC_BUTTON_OPEN_LOG) {
                std::wstring logDir = EncoderConfig::GetLogDirectoryPath();
                ShellExecuteW(hwnd, L"open", logDir.c_str(), NULL, NULL, SW_SHOWNORMAL);
                return TRUE;
            }

            if (id == IDOK) {
                if (state->templateMode) {
                    wchar_t nameBuf[256] = {};
                    GetDlgItemTextW(hwnd, IDC_EDIT_TEMPLATE_NAME, nameBuf, 256);
                    std::wstring name = nameBuf;
                    size_t first = name.find_first_not_of(L" \t");
                    size_t last = name.find_last_not_of(L" \t");
                    name = first == std::wstring::npos ? std::wstring() : name.substr(first, last - first + 1);
                    bool english = state->lang == UILanguage::English;
                    bool taken = false;
                    for (const auto& r : state->reservedNames) taken = taken || r == name;
                    if (name.empty() || taken) {
                        MessageBoxW(hwnd, name.empty() ? (english ? L"Enter a name." : L"設定名を入力してください。")
                                                       : (english ? L"This name is already used." : L"この設定名はすでに使われています。"),
                                    english ? L"Edit Template" : L"テンプレートの編集", MB_OK | MB_ICONWARNING);
                        return TRUE;
                    }
                    if (state->templateName) *(state->templateName) = name;
                    ReadConfigFromUI(hwnd, *(state->config));
                    state->config->ValidateAndCorrect();
                } else {
                    ReadConfigFromUI(hwnd, *(state->config));
                    state->config->ValidateAndCorrect();
                    state->config->Save();
                }
                EndDialog(hwnd, IDOK);
                return TRUE;
            }

            if (id == IDCANCEL) {
                EndDialog(hwnd, IDCANCEL);
                return TRUE;
            }
            break;
        }

        case WM_CLOSE:
            EndDialog(hwnd, IDCANCEL);
            return TRUE;

        case kLanguageChangedMessage: {
            if (!state) break;
            int selLang = static_cast<int>(SendDlgItemMessageW(hwnd, IDC_COMBO_LANGUAGE, CB_GETCURSEL, 0, 0));
            if (selLang < 0) selLang = 0;
            EncoderConfig curCfg = *(state->config);
            ReadConfigFromUI(hwnd, curCfg);
            curCfg.ui_language = selLang;
            state->config->ui_language = selLang;
            state->lang = ResolveLanguage(selLang);
            state->initializing = true;
            ApplyLanguage(hwnd, state);
            PopulateUIFromConfig(hwnd, curCfg);
            RefreshTemplateCombo(hwnd, state);
            TabCtrl_SetCurSel(GetDlgItem(hwnd, IDC_TAB_MAIN), state->activeTab);
            UpdateTabVisibility(hwnd, -1);
            UpdateTabVisibility(hwnd, state->activeTab);
            state->initializing = false;
            RedrawWindow(hwnd, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN | RDW_UPDATENOW);
            return TRUE;
        }
        }

        return FALSE;
    }


}

INT_PTR ShowEncoderSettingsDialog(HWND hParent, EncoderConfig& config, int initialTab) {
    CThemeActivationContext actCtx;
    INITCOMMONCONTROLSEX icc = { sizeof(INITCOMMONCONTROLSEX), ICC_STANDARD_CLASSES | ICC_TAB_CLASSES | ICC_UPDOWN_CLASS };
    InitCommonControlsEx(&icc);
    DialogState state;
    state.config = &config;
    state.activeTab = initialTab;
    return DialogBoxParamW(g_hInst, MAKEINTRESOURCEW(IDD_ENCODER_CONFIG), hParent, DialogProc, reinterpret_cast<LPARAM>(&state));
}

INT_PTR ShowTemplateEditor(HWND hParent, EncoderConfig& config, std::wstring& name, const std::vector<std::wstring>& reserved, int ui_language) {
    EncoderConfig working = config;
    working.ui_language = ui_language;
    std::wstring workingName = name;
    DialogState state;
    state.config = &working;
    state.templateMode = true;
    state.templateName = &workingName;
    state.reservedNames = reserved;
    INT_PTR res = DialogBoxParamW(g_hInst, MAKEINTRESOURCEW(IDD_ENCODER_CONFIG), hParent, DialogProc, reinterpret_cast<LPARAM>(&state));
    if (res == IDOK) {
        int keepLanguage = config.ui_language;
        std::wstring keepPath = config.ffmpeg_path;
        config = working;
        config.ui_language = keepLanguage;
        config.ffmpeg_path = keepPath;
        name = workingName;
    }
    return res;
}
