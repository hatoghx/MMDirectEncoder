#include "template_manager.h"
#include "property_dialog.h"
#include "resource.h"
#include "../config/templates.h"

#include <commdlg.h>
#include <string>
#include <vector>

extern HINSTANCE g_hInst;

namespace {
    struct ManagerState {
        std::vector<EncoderTemplate> templates;
        std::wstring defaultId;
        EncoderConfig current;
        int ui_language = 0;
        bool english = false;
    };

    bool IsEnglish(const ManagerState* m) {
        return m->english;
    }

    std::vector<std::wstring> ReservedNames(const ManagerState* m, const std::wstring& except) {
        std::vector<std::wstring> names;
        for (const auto& t : m->templates) {
            if (t.builtin) {
                names.push_back(TemplateDisplayName(t, false));
                names.push_back(TemplateDisplayName(t, true));
            } else if (t.name != except) {
                names.push_back(t.name);
            }
        }
        return names;
    }

    int SelectedTemplateIndex(HWND hwnd) {
        int sel = static_cast<int>(SendDlgItemMessageW(hwnd, IDC_COMBO_TEMPLATE_NAME, CB_GETCURSEL, 0, 0));
        if (sel < 0) return -1;
        return static_cast<int>(SendDlgItemMessageW(hwnd, IDC_COMBO_TEMPLATE_NAME, CB_GETITEMDATA, sel, 0));
    }

    void RefreshManager(HWND hwnd, ManagerState* m, const std::wstring& selectId) {
        bool english = IsEnglish(m);
        HWND def = GetDlgItem(hwnd, IDC_COMBO_DEFAULT_TEMPLATE);
        HWND names = GetDlgItem(hwnd, IDC_COMBO_TEMPLATE_NAME);
        SendMessageW(def, CB_RESETCONTENT, 0, 0);
        SendMessageW(names, CB_RESETCONTENT, 0, 0);
        int defSel = 0;
        int nameSel = 0;
        for (size_t i = 0; i < m->templates.size(); ++i) {
            std::wstring label = TemplateDisplayName(m->templates[i], english);
            int a = static_cast<int>(SendMessageW(def, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(label.c_str())));
            SendMessageW(def, CB_SETITEMDATA, a, static_cast<LPARAM>(i));
            int b = static_cast<int>(SendMessageW(names, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(label.c_str())));
            SendMessageW(names, CB_SETITEMDATA, b, static_cast<LPARAM>(i));
            if (m->templates[i].id == m->defaultId) defSel = a;
            if (m->templates[i].id == selectId) nameSel = b;
        }
        SendMessageW(def, CB_SETCURSEL, defSel, 0);
        SendMessageW(names, CB_SETCURSEL, nameSel, 0);

        int idx = SelectedTemplateIndex(hwnd);
        bool user = idx >= 0 && !m->templates[static_cast<size_t>(idx)].builtin;
        EnableWindow(GetDlgItem(hwnd, IDC_BUTTON_TEMPLATE_EDIT), user ? TRUE : FALSE);
        EnableWindow(GetDlgItem(hwnd, IDC_BUTTON_TEMPLATE_DELETE), user ? TRUE : FALSE);
        std::wstring summary = idx >= 0 ? DescribeTemplate(m->templates[static_cast<size_t>(idx)].settings, english) : std::wstring();
        SetDlgItemTextW(hwnd, IDC_STATIC_TEMPLATE_SUMMARY, summary.c_str());
    }

    std::wstring SelectedTemplateId(HWND hwnd, const ManagerState* m) {
        int idx = SelectedTemplateIndex(hwnd);
        return idx >= 0 ? m->templates[static_cast<size_t>(idx)].id : std::wstring();
    }

    std::wstring PickJsonFile(HWND hwnd, bool save, bool english) {
        wchar_t file[MAX_PATH] = L"MMDirectEncoder_templates.json";
        if (!save) file[0] = L'\0';
        const wchar_t filter[] = L"JSON (*.json)\0*.json\0\0";
        OPENFILENAMEW ofn;
        ZeroMemory(&ofn, sizeof(ofn));
        ofn.lStructSize = sizeof(ofn);
        ofn.hwndOwner = hwnd;
        ofn.lpstrFilter = filter;
        ofn.lpstrFile = file;
        ofn.nMaxFile = MAX_PATH;
        ofn.lpstrDefExt = L"json";
        ofn.lpstrTitle = save ? (english ? L"Save All Templates" : L"すべてを保存") : (english ? L"Load Templates" : L"読み込み");
        ofn.Flags = save ? (OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR) : (OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR);
        BOOL ok = save ? GetSaveFileNameW(&ofn) : GetOpenFileNameW(&ofn);
        return ok ? std::wstring(file) : std::wstring();
    }

    INT_PTR CALLBACK ManagerProc(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam) {
        ManagerState* m = reinterpret_cast<ManagerState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        switch (uMsg) {
        case WM_INITDIALOG: {
            m = reinterpret_cast<ManagerState*>(lParam);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(m));
            bool english = IsEnglish(m);
            SetWindowTextW(hwnd, english ? L"Output Templates" : L"出力テンプレート");
            SetDlgItemTextW(hwnd, IDC_GROUP_DEFAULTS, english ? L"Defaults" : L"初期設定");
            SetDlgItemTextW(hwnd, IDC_STATIC_DEFAULT_TEMPLATE, english ? L"Default Template" : L"既定のテンプレート");
            SetDlgItemTextW(hwnd, IDC_GROUP_SETTINGS, english ? L"Settings" : L"設定");
            SetDlgItemTextW(hwnd, IDC_STATIC_TEMPLATE_NAME, english ? L"Name" : L"設定名");
            SetDlgItemTextW(hwnd, IDC_BUTTON_TEMPLATE_NEW, english ? L"New..." : L"新規...");
            SetDlgItemTextW(hwnd, IDC_BUTTON_TEMPLATE_EDIT, english ? L"Edit..." : L"編集...");
            SetDlgItemTextW(hwnd, IDC_BUTTON_TEMPLATE_DELETE, english ? L"Delete" : L"削除");
            SetDlgItemTextW(hwnd, IDC_BUTTON_TEMPLATE_SAVEALL, english ? L"Save All..." : L"すべてを保存...");
            SetDlgItemTextW(hwnd, IDC_BUTTON_TEMPLATE_LOAD, english ? L"Load..." : L"読み込み...");
            SetDlgItemTextW(hwnd, IDOK, L"OK");
            SetDlgItemTextW(hwnd, IDCANCEL, english ? L"Cancel" : L"キャンセル");
            RefreshManager(hwnd, m, m->defaultId);
            return TRUE;
        }
        case WM_COMMAND: {
            WORD id = LOWORD(wParam);
            WORD code = HIWORD(wParam);
            bool english = m && IsEnglish(m);
            if (id == IDC_COMBO_TEMPLATE_NAME && code == CBN_SELCHANGE) {
                RefreshManager(hwnd, m, SelectedTemplateId(hwnd, m));
                return TRUE;
            }
            if (id == IDC_COMBO_DEFAULT_TEMPLATE && code == CBN_SELCHANGE) {
                int sel = static_cast<int>(SendDlgItemMessageW(hwnd, IDC_COMBO_DEFAULT_TEMPLATE, CB_GETCURSEL, 0, 0));
                if (sel >= 0) {
                    size_t idx = static_cast<size_t>(SendDlgItemMessageW(hwnd, IDC_COMBO_DEFAULT_TEMPLATE, CB_GETITEMDATA, sel, 0));
                    if (idx < m->templates.size()) m->defaultId = m->templates[idx].id;
                }
                return TRUE;
            }
            if (id == IDC_BUTTON_TEMPLATE_NEW) {
                std::vector<std::wstring> reserved = ReservedNames(m, std::wstring());
                std::wstring name;
                for (int n = 1; n < 1000; ++n) {
                    name = (english ? L"Untitled " : L"名称未設定 ") + std::to_wstring(n);
                    bool taken = false;
                    for (const auto& r : reserved) taken = taken || r == name;
                    if (!taken) break;
                }
                EncoderConfig cfg = m->current;
                if (ShowTemplateEditor(hwnd, cfg, name, reserved, m->ui_language) == IDOK) {
                    EncoderTemplate t;
                    t.name = name;
                    t.id = UserTemplateId(name);
                    t.settings = cfg;
                    m->templates.push_back(t);
                    RefreshManager(hwnd, m, t.id);
                }
                return TRUE;
            }
            if (id == IDC_BUTTON_TEMPLATE_EDIT) {
                int idx = SelectedTemplateIndex(hwnd);
                if (idx < 0 || m->templates[static_cast<size_t>(idx)].builtin) return TRUE;
                EncoderTemplate& t = m->templates[static_cast<size_t>(idx)];
                std::wstring name = t.name;
                EncoderConfig cfg = t.settings;
                if (ShowTemplateEditor(hwnd, cfg, name, ReservedNames(m, t.name), m->ui_language) == IDOK) {
                    std::wstring oldId = t.id;
                    t.name = name;
                    t.id = UserTemplateId(name);
                    t.settings = cfg;
                    if (m->defaultId == oldId) m->defaultId = t.id;
                    RefreshManager(hwnd, m, t.id);
                }
                return TRUE;
            }
            if (id == IDC_BUTTON_TEMPLATE_DELETE) {
                int idx = SelectedTemplateIndex(hwnd);
                if (idx < 0 || m->templates[static_cast<size_t>(idx)].builtin) return TRUE;
                std::wstring question = (english ? L"Delete \"" : L"「") + m->templates[static_cast<size_t>(idx)].name + (english ? L"\"?" : L"」を削除しますか？");
                if (MessageBoxW(hwnd, question.c_str(), english ? L"Output Templates" : L"出力テンプレート", MB_YESNO | MB_ICONQUESTION) != IDYES) return TRUE;
                if (m->defaultId == m->templates[static_cast<size_t>(idx)].id) m->defaultId = GetBuiltinTemplates().front().id;
                m->templates.erase(m->templates.begin() + idx);
                RefreshManager(hwnd, m, m->defaultId);
                return TRUE;
            }
            if (id == IDC_BUTTON_TEMPLATE_SAVEALL) {
                std::wstring path = PickJsonFile(hwnd, true, english);
                if (!path.empty() && !ExportTemplates(path, m->templates)) {
                    MessageBoxW(hwnd, english ? L"The file could not be saved." : L"ファイルを保存できませんでした。", english ? L"Output Templates" : L"出力テンプレート", MB_OK | MB_ICONWARNING);
                }
                return TRUE;
            }
            if (id == IDC_BUTTON_TEMPLATE_LOAD) {
                std::wstring path = PickJsonFile(hwnd, false, english);
                if (path.empty()) return TRUE;
                std::vector<EncoderTemplate> imported;
                if (!ImportTemplates(path, imported)) {
                    MessageBoxW(hwnd, english ? L"The file could not be read." : L"ファイルを読み込めませんでした。", english ? L"Output Templates" : L"出力テンプレート", MB_OK | MB_ICONWARNING);
                    return TRUE;
                }
                std::wstring lastId;
                for (auto& t : imported) {
                    std::vector<std::wstring> builtinNames;
                    for (const auto& b : m->templates) {
                        if (b.builtin) {
                            builtinNames.push_back(TemplateDisplayName(b, false));
                            builtinNames.push_back(TemplateDisplayName(b, true));
                        }
                    }
                    std::wstring base = t.name;
                    for (int n = 2; n < 1000; ++n) {
                        bool clash = false;
                        for (const auto& b : builtinNames) clash = clash || b == t.name;
                        if (!clash) break;
                        t.name = base + L" (" + std::to_wstring(n) + L")";
                    }
                    t.id = UserTemplateId(t.name);
                    bool replaced = false;
                    for (auto& existing : m->templates) {
                        if (!existing.builtin && existing.name == t.name) {
                            existing = t;
                            replaced = true;
                            break;
                        }
                    }
                    if (!replaced) m->templates.push_back(t);
                    lastId = t.id;
                }
                RefreshManager(hwnd, m, lastId.empty() ? m->defaultId : lastId);
                return TRUE;
            }
            if (id == IDOK) {
                if (!SaveUserTemplates(m->templates)) {
                    MessageBoxW(hwnd, english ? L"The templates could not be saved." : L"テンプレートを保存できませんでした。", english ? L"Output Templates" : L"出力テンプレート", MB_OK | MB_ICONWARNING);
                    return TRUE;
                }
                SetDefaultTemplateId(m->defaultId);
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
        }
        return FALSE;
    }
}

INT_PTR ShowTemplateManager(HWND hParent, const EncoderConfig& current, int ui_language) {
    ManagerState m;
    m.templates = GetAllTemplates();
    m.defaultId = GetDefaultTemplateId();
    if (!FindTemplate(m.templates, m.defaultId)) m.defaultId = m.templates.front().id;
    m.current = current;
    m.ui_language = ui_language;
    EncoderConfig probe;
    probe.ui_language = ui_language;
    m.english = probe.ResolvedLanguage() == 2;
    return DialogBoxParamW(g_hInst, MAKEINTRESOURCEW(IDD_TEMPLATE_MANAGER), hParent, ManagerProc, reinterpret_cast<LPARAM>(&m));
}
