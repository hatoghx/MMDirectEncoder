#pragma once

#include <windows.h>
#include <streams.h>

class CNullStreamSink;

class CNullStreamSinkPin : public CBaseInputPin, public IStream
{
public:
    CNullStreamSinkPin(CNullStreamSink* pFilter, CCritSec* pLock, HRESULT* phr);

    DECLARE_IUNKNOWN
    STDMETHODIMP NonDelegatingQueryInterface(REFIID riid, void** ppv) override;

    HRESULT CheckMediaType(const CMediaType* pmt) override;
    STDMETHODIMP Receive(IMediaSample* pSample) override;
    STDMETHODIMP EndOfStream() override;

    STDMETHODIMP Read(void* pv, ULONG cb, ULONG* pcbRead) override;
    STDMETHODIMP Write(const void* pv, ULONG cb, ULONG* pcbWritten) override;
    STDMETHODIMP Seek(LARGE_INTEGER dlibMove, DWORD dwOrigin, ULARGE_INTEGER* plibNewPosition) override;
    STDMETHODIMP SetSize(ULARGE_INTEGER libNewSize) override;
    STDMETHODIMP CopyTo(IStream* pstm, ULARGE_INTEGER cb, ULARGE_INTEGER* pcbRead, ULARGE_INTEGER* pcbWritten) override;
    STDMETHODIMP Commit(DWORD grfCommitFlags) override;
    STDMETHODIMP Revert() override;
    STDMETHODIMP LockRegion(ULARGE_INTEGER libOffset, ULARGE_INTEGER cb, DWORD dwLockType) override;
    STDMETHODIMP UnlockRegion(ULARGE_INTEGER libOffset, ULARGE_INTEGER cb, DWORD dwLockType) override;
    STDMETHODIMP Stat(STATSTG* pstatstg, DWORD grfStatFlag) override;
    STDMETHODIMP Clone(IStream** ppstm) override;

private:
    CNullStreamSink* m_pSink;
    CCritSec m_streamLock;
    ULONGLONG m_position = 0;
    ULONGLONG m_size = 0;
};

class CNullStreamSink : public CBaseFilter, public IAMFilterMiscFlags
{
public:
    static CNullStreamSink* Create();
    ~CNullStreamSink();

    DECLARE_IUNKNOWN
    STDMETHODIMP NonDelegatingQueryInterface(REFIID riid, void** ppv) override;

    int GetPinCount() override;
    CBasePin* GetPin(int n) override;

    STDMETHODIMP_(ULONG) GetMiscFlags() override;

    void SignalComplete();

private:
    CNullStreamSink(HRESULT* phr);

    CCritSec m_filterLock;
    CNullStreamSinkPin* m_pPin = NULL;
};
