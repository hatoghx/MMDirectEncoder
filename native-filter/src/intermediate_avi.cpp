#include "intermediate_avi.h"
#include "null_stream_sink.h"
#include "../../config/win_util.h"

#include <vector>

extern HINSTANCE g_hInst;

namespace {
    bool SafeDeleteFileWithRetry(const std::wstring& path, int maxRetries, DWORD delayMs) {
        if (path.empty()) return true;
        for (int i = 0; i < maxRetries; i++) {
            if (!winutil::FileExists(path)) return true;
            if (DeleteFileW(path.c_str())) return true;
            if (GetLastError() == ERROR_FILE_NOT_FOUND) return true;
            Sleep(delayMs);
        }
        return !winutil::FileExists(path);
    }

    void LaunchAviCleanup(const std::wstring& path) {
        wchar_t module[MAX_PATH];
        DWORD len = GetModuleFileNameW(g_hInst, module, MAX_PATH);
        if (len == 0 || len >= MAX_PATH) return;
        std::wstring dir(module, len);
        size_t slash = dir.find_last_of(L"\\/");
        if (slash == std::wstring::npos) return;
        std::wstring exe = dir.substr(0, slash) + L"\\MMDirectEncoderConfig.exe";
        if (!winutil::FileExists(exe)) return;
        std::wstring cmd = L"\"" + exe + L"\" --cleanup-avi " + std::to_wstring(GetCurrentProcessId()) + L" \"" + path + L"\"";
        STARTUPINFOW si;
        ZeroMemory(&si, sizeof(si));
        si.cb = sizeof(si);
        PROCESS_INFORMATION pi;
        ZeroMemory(&pi, sizeof(pi));
        std::vector<wchar_t> buf(cmd.begin(), cmd.end());
        buf.push_back(L'\0');
        if (CreateProcessW(exe.c_str(), buf.data(), NULL, NULL, FALSE, CREATE_NO_WINDOW | DETACHED_PROCESS, NULL, NULL, &si, &pi)) {
            CloseHandle(pi.hThread);
            CloseHandle(pi.hProcess);
        }
    }
}

IFileSinkFilter* IntermediateAvi::FindFileSink(IFilterGraph* graph) const {
    if (!graph) return NULL;
    IEnumFilters* enumerator = NULL;
    if (FAILED(graph->EnumFilters(&enumerator)) || !enumerator) return NULL;
    IFileSinkFilter* found = NULL;
    IBaseFilter* filter = NULL;
    while (!found && enumerator->Next(1, &filter, NULL) == S_OK) {
        IFileSinkFilter* sink = NULL;
        if (SUCCEEDED(filter->QueryInterface(IID_IFileSinkFilter, reinterpret_cast<void**>(&sink))) && sink) {
            found = sink;
        }
        filter->Release();
        filter = NULL;
    }
    enumerator->Release();
    return found;
}

void IntermediateAvi::ReplaceFileWriter(IFilterGraph* graph, IPin* muxInput) {
    if (!graph || !muxInput) return;
    PIN_INFO muxInfo;
    if (FAILED(muxInput->QueryPinInfo(&muxInfo)) || !muxInfo.pFilter) return;
    IBaseFilter* mux = muxInfo.pFilter;
    IEnumPins* pins = NULL;
    if (SUCCEEDED(mux->EnumPins(&pins)) && pins) {
        IPin* muxOut = NULL;
        bool done = false;
        while (!done && pins->Next(1, &muxOut, NULL) == S_OK) {
            PIN_DIRECTION dir = PINDIR_INPUT;
            IPin* writerIn = NULL;
            if (SUCCEEDED(muxOut->QueryDirection(&dir)) && dir == PINDIR_OUTPUT &&
                SUCCEEDED(muxOut->ConnectedTo(&writerIn)) && writerIn) {
                PIN_INFO writerInfo;
                if (SUCCEEDED(writerIn->QueryPinInfo(&writerInfo)) && writerInfo.pFilter) {
                    IBaseFilter* writer = writerInfo.pFilter;
                    IFileSinkFilter* fileSink = NULL;
                    if (SUCCEEDED(writer->QueryInterface(IID_IFileSinkFilter, reinterpret_cast<void**>(&fileSink))) && fileSink) {
                        LPOLESTR path = NULL;
                        std::wstring current;
                        if (SUCCEEDED(fileSink->GetCurFile(&path, NULL)) && path) {
                            current = path;
                            CoTaskMemFree(path);
                        }
                        fileSink->Release();
                        if (!current.empty() && SwapToNullSink(graph, muxOut, writerIn, writer)) {
                            m_redirectedPath = current;
                        }
                        done = true;
                    }
                    writer->Release();
                }
                writerIn->Release();
            }
            muxOut->Release();
            muxOut = NULL;
        }
        pins->Release();
    }
    mux->Release();
}

bool IntermediateAvi::SwapToNullSink(IFilterGraph* graph, IPin* muxOut, IPin* writerIn, IBaseFilter* writer) {
    CNullStreamSink* nullSink = CNullStreamSink::Create();
    if (!nullSink) return false;
    IBaseFilter* nullFilter = static_cast<IBaseFilter*>(nullSink);
    bool ok = false;
    if (SUCCEEDED(graph->AddFilter(nullFilter, L"MMDirectEncoder Null Sink"))) {
        IPin* nullIn = nullSink->GetPin(0);
        if (SUCCEEDED(graph->Disconnect(muxOut)) && SUCCEEDED(graph->Disconnect(writerIn))) {
            if (SUCCEEDED(graph->ConnectDirect(muxOut, nullIn, NULL))) {
                writer->AddRef();
                ok = SUCCEEDED(graph->RemoveFilter(writer));
                if (!ok) {
                    graph->Disconnect(muxOut);
                    graph->Disconnect(nullIn);
                    graph->ConnectDirect(muxOut, writerIn, NULL);
                }
                writer->Release();
            } else {
                graph->ConnectDirect(muxOut, writerIn, NULL);
            }
        }
        if (!ok) {
            graph->RemoveFilter(nullFilter);
        }
    }
    nullFilter->Release();
    return ok;
}

void IntermediateAvi::Resolve(IFilterGraph* graph) {
    m_path.clear();
    m_redirected = false;
    m_deletePending = false;
    m_earlyDeleted = false;
    IFileSinkFilter* sink = FindFileSink(graph);
    if (sink) {
        LPOLESTR path = NULL;
        if (SUCCEEDED(sink->GetCurFile(&path, NULL)) && path) {
            m_path = path;
            CoTaskMemFree(path);
        }
        sink->Release();
        return;
    }
    if (!m_redirectedPath.empty()) {
        m_path = m_redirectedPath;
        m_redirected = true;
    }
}

void IntermediateAvi::TryEarlyDelete() {
    if (!m_redirected || m_path.empty()) return;
    if (!winutil::FileExists(m_path)) return;
    if (DeleteFileW(m_path.c_str())) {
        m_earlyDeleted = true;
    }
}

void IntermediateAvi::OnFrame(long long framesReceived) {
    if (!m_earlyDeleted && (framesReceived <= 3 || framesReceived % 10 == 0)) {
        TryEarlyDelete();
    }
}

void IntermediateAvi::Delete() {
    if (m_path.empty()) return;
    if (SafeDeleteFileWithRetry(m_path, 10, 100)) {
        m_deletePending = false;
        return;
    }
    m_deletePending = true;
    LaunchAviCleanup(m_path);
}

void IntermediateAvi::DeleteBeforePostProcess() {
    if (m_redirected) Delete();
}

void IntermediateAvi::DeleteAfterPostProcess() {
    if (!m_redirected) Delete();
}

void IntermediateAvi::CleanupOnDestroy() {
    if (m_deletePending && !m_path.empty()) {
        SafeDeleteFileWithRetry(m_path, 5, 50);
    }
}

std::wstring IntermediateAvi::Describe() const {
    if (m_path.empty()) return L"unknown";
    if (!m_redirected) return L"written by MMD, deleted after export";
    if (m_earlyDeleted && !m_deletePending) return L"not written, empty file removed at recording start";
    return m_deletePending ? L"not written, empty file scheduled for deletion" : L"not written, empty file deleted";
}
