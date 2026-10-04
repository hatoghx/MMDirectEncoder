#pragma once

#include <windows.h>
#include <streams.h>
#include <string>

class IntermediateAvi {
public:
    void ReplaceFileWriter(IFilterGraph* graph, IPin* muxInput);
    void Resolve(IFilterGraph* graph);
    void TryEarlyDelete();
    void OnFrame(long long framesReceived);
    void DeleteBeforePostProcess();
    void DeleteAfterPostProcess();
    void CleanupOnDestroy();

    const std::wstring& Path() const { return m_path; }
    bool Redirected() const { return m_redirected; }
    std::wstring Describe() const;

private:
    IFileSinkFilter* FindFileSink(IFilterGraph* graph) const;
    bool SwapToNullSink(IFilterGraph* graph, IPin* muxOut, IPin* writerIn, IBaseFilter* writer);
    void Delete();

    std::wstring m_path;
    std::wstring m_redirectedPath;
    bool m_redirected = false;
    bool m_deletePending = false;
    bool m_earlyDeleted = false;
};
