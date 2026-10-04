#include "null_stream_sink.h"

#include <cstring>

namespace {
    const GUID CLSID_NullStreamSink = {
        0x5B1E6C3A, 0x8F2D, 0x4E71,
        {0x9A, 0x40, 0x2C, 0x7D, 0x13, 0xE5, 0x86, 0xB9}};
}

CNullStreamSinkPin::CNullStreamSinkPin(CNullStreamSink* pFilter, CCritSec* pLock, HRESULT* phr)
    : CBaseInputPin(NAME("MMDirectEncoder Null Sink Input"), pFilter, pLock, phr, L"Input"),
      m_pSink(pFilter)
{
}

STDMETHODIMP CNullStreamSinkPin::NonDelegatingQueryInterface(REFIID riid, void** ppv) {
    if (!ppv) return E_POINTER;
    if (riid == IID_IStream) {
        return GetInterface(static_cast<IStream*>(this), ppv);
    }
    return CBaseInputPin::NonDelegatingQueryInterface(riid, ppv);
}

HRESULT CNullStreamSinkPin::CheckMediaType(const CMediaType* pmt) {
    if (!pmt) return E_POINTER;
    return pmt->majortype == MEDIATYPE_Stream ? S_OK : VFW_E_TYPE_NOT_ACCEPTED;
}

STDMETHODIMP CNullStreamSinkPin::Receive(IMediaSample* pSample) {
    HRESULT hr = CBaseInputPin::Receive(pSample);
    if (hr != S_OK) return hr;
    REFERENCE_TIME tStart = 0, tEnd = 0;
    if (pSample && SUCCEEDED(pSample->GetTime(&tStart, &tEnd)) && tEnd > tStart && tStart >= 0) {
        CAutoLock lock(&m_streamLock);
        ULONGLONG end = static_cast<ULONGLONG>(tEnd);
        if (end > m_size) m_size = end;
    }
    return S_OK;
}

STDMETHODIMP CNullStreamSinkPin::EndOfStream() {
    HRESULT hr = CheckStreaming();
    if (hr != S_OK) return hr;
    m_pSink->SignalComplete();
    return S_OK;
}

STDMETHODIMP CNullStreamSinkPin::Read(void* pv, ULONG cb, ULONG* pcbRead) {
    if (!pv && cb > 0) return STG_E_INVALIDPOINTER;
    CAutoLock lock(&m_streamLock);
    ULONG available = 0;
    if (m_position < m_size) {
        ULONGLONG left = m_size - m_position;
        available = left < cb ? static_cast<ULONG>(left) : cb;
    }
    if (available > 0) memset(pv, 0, available);
    m_position += available;
    if (pcbRead) *pcbRead = available;
    return available == cb ? S_OK : S_FALSE;
}

STDMETHODIMP CNullStreamSinkPin::Write(const void* pv, ULONG cb, ULONG* pcbWritten) {
    if (!pv && cb > 0) return STG_E_INVALIDPOINTER;
    CAutoLock lock(&m_streamLock);
    m_position += cb;
    if (m_position > m_size) m_size = m_position;
    if (pcbWritten) *pcbWritten = cb;
    return S_OK;
}

STDMETHODIMP CNullStreamSinkPin::Seek(LARGE_INTEGER dlibMove, DWORD dwOrigin, ULARGE_INTEGER* plibNewPosition) {
    CAutoLock lock(&m_streamLock);
    LONGLONG base = 0;
    switch (dwOrigin) {
    case STREAM_SEEK_SET: base = 0; break;
    case STREAM_SEEK_CUR: base = static_cast<LONGLONG>(m_position); break;
    case STREAM_SEEK_END: base = static_cast<LONGLONG>(m_size); break;
    default: return STG_E_INVALIDFUNCTION;
    }
    LONGLONG target = base + dlibMove.QuadPart;
    if (target < 0) return STG_E_INVALIDFUNCTION;
    m_position = static_cast<ULONGLONG>(target);
    if (plibNewPosition) plibNewPosition->QuadPart = m_position;
    return S_OK;
}

STDMETHODIMP CNullStreamSinkPin::SetSize(ULARGE_INTEGER libNewSize) {
    CAutoLock lock(&m_streamLock);
    m_size = libNewSize.QuadPart;
    return S_OK;
}

STDMETHODIMP CNullStreamSinkPin::CopyTo(IStream*, ULARGE_INTEGER, ULARGE_INTEGER*, ULARGE_INTEGER*) {
    return E_NOTIMPL;
}

STDMETHODIMP CNullStreamSinkPin::Commit(DWORD) {
    return S_OK;
}

STDMETHODIMP CNullStreamSinkPin::Revert() {
    return S_OK;
}

STDMETHODIMP CNullStreamSinkPin::LockRegion(ULARGE_INTEGER, ULARGE_INTEGER, DWORD) {
    return STG_E_INVALIDFUNCTION;
}

STDMETHODIMP CNullStreamSinkPin::UnlockRegion(ULARGE_INTEGER, ULARGE_INTEGER, DWORD) {
    return STG_E_INVALIDFUNCTION;
}

STDMETHODIMP CNullStreamSinkPin::Stat(STATSTG* pstatstg, DWORD) {
    if (!pstatstg) return STG_E_INVALIDPOINTER;
    CAutoLock lock(&m_streamLock);
    ZeroMemory(pstatstg, sizeof(*pstatstg));
    pstatstg->type = STGTY_STREAM;
    pstatstg->cbSize.QuadPart = m_size;
    return S_OK;
}

STDMETHODIMP CNullStreamSinkPin::Clone(IStream** ppstm) {
    if (ppstm) *ppstm = NULL;
    return E_NOTIMPL;
}

CNullStreamSink* CNullStreamSink::Create() {
    HRESULT hr = S_OK;
    CNullStreamSink* sink = new CNullStreamSink(&hr);
    if (FAILED(hr) || !sink->m_pPin) {
        delete sink;
        return NULL;
    }
    sink->AddRef();
    return sink;
}

CNullStreamSink::CNullStreamSink(HRESULT* phr)
    : CBaseFilter(NAME("MMDirectEncoder Null Sink"), NULL, &m_filterLock, CLSID_NullStreamSink)
{
    m_pPin = new CNullStreamSinkPin(this, &m_filterLock, phr);
}

CNullStreamSink::~CNullStreamSink() {
    delete m_pPin;
}

STDMETHODIMP CNullStreamSink::NonDelegatingQueryInterface(REFIID riid, void** ppv) {
    if (!ppv) return E_POINTER;
    if (riid == IID_IAMFilterMiscFlags) {
        return GetInterface(static_cast<IAMFilterMiscFlags*>(this), ppv);
    }
    return CBaseFilter::NonDelegatingQueryInterface(riid, ppv);
}

int CNullStreamSink::GetPinCount() {
    return 1;
}

CBasePin* CNullStreamSink::GetPin(int n) {
    return n == 0 ? m_pPin : NULL;
}

STDMETHODIMP_(ULONG) CNullStreamSink::GetMiscFlags() {
    return AM_FILTER_MISC_FLAGS_IS_RENDERER;
}

void CNullStreamSink::SignalComplete() {
    NotifyEvent(EC_COMPLETE, S_OK, reinterpret_cast<LONG_PTR>(static_cast<IBaseFilter*>(this)));
}
