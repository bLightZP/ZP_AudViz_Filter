#pragma once
#include <atomic>
#include <cmath>
#include <functional>

// A controllable upstream source contract, never a hardware/device operation.
class SeekingFixture : public IMediaSeeking {
  public:
    std::atomic<unsigned> seekCalls{0}, rateCalls{0};
    std::atomic<LONGLONG> position{0}, stop{100000000};
    std::atomic<double> rate{1};
    std::atomic<HRESULT> queryResult{S_OK};
    std::function<void()> beforePosition;
    static constexpr DWORD Caps = AM_SEEKING_CanSeekAbsolute | AM_SEEKING_CanGetDuration |
                                  AM_SEEKING_CanGetStopPos | AM_SEEKING_CanGetCurrentPos;
    STDMETHODIMP GetCapabilities(DWORD* value) override {
        if (!value)
            return E_POINTER;
        *value = Caps;
        return S_OK;
    }
    STDMETHODIMP CheckCapabilities(DWORD* value) override {
        if (!value)
            return E_POINTER;
        const auto wanted = *value;
        *value &= Caps;
        return *value == wanted ? S_OK : *value ? S_FALSE : E_FAIL;
    }
    STDMETHODIMP IsFormatSupported(const GUID* format) override {
        return !format ? E_POINTER : *format == TIME_FORMAT_MEDIA_TIME ? S_OK : S_FALSE;
    }
    STDMETHODIMP QueryPreferredFormat(GUID* format) override {
        if (!format)
            return E_POINTER;
        *format = TIME_FORMAT_MEDIA_TIME;
        return S_OK;
    }
    STDMETHODIMP GetTimeFormat(GUID* format) override { return QueryPreferredFormat(format); }
    STDMETHODIMP IsUsingTimeFormat(const GUID* format) override { return IsFormatSupported(format); }
    STDMETHODIMP SetTimeFormat(const GUID* format) override { return IsFormatSupported(format); }
    STDMETHODIMP GetDuration(LONGLONG* value) override {
        if (!value)
            return E_POINTER;
        if (FAILED(queryResult.load()))
            return queryResult;
        *value = 100000000;
        return S_OK;
    }
    STDMETHODIMP GetStopPosition(LONGLONG* value) override {
        if (!value)
            return E_POINTER;
        *value = stop;
        return S_OK;
    }
    STDMETHODIMP GetCurrentPosition(LONGLONG* value) override {
        if (!value)
            return E_POINTER;
        if (beforePosition)
            beforePosition();
        *value = position;
        return S_OK;
    }
    STDMETHODIMP ConvertTimeFormat(LONGLONG* target, const GUID* targetFormat, LONGLONG source,
                                   const GUID* sourceFormat) override {
        if (!target)
            return E_POINTER;
        if ((targetFormat && *targetFormat != TIME_FORMAT_MEDIA_TIME) ||
            (sourceFormat && *sourceFormat != TIME_FORMAT_MEDIA_TIME))
            return E_INVALIDARG;
        *target = source;
        return S_OK;
    }
    STDMETHODIMP SetPositions(LONGLONG* current, DWORD currentFlags, LONGLONG* end,
                              DWORD stopFlags) override {
        ++seekCalls;
        if ((currentFlags & AM_SEEKING_PositioningBitsMask) && !current)
            return E_POINTER;
        if ((stopFlags & AM_SEEKING_PositioningBitsMask) && !end)
            return E_POINTER;
        if (current) {
            if ((currentFlags & AM_SEEKING_PositioningBitsMask) == AM_SEEKING_AbsolutePositioning)
                position = *current;
            else if ((currentFlags & AM_SEEKING_PositioningBitsMask) == AM_SEEKING_RelativePositioning)
                position += *current;
            if (currentFlags & AM_SEEKING_ReturnTime)
                *current = position;
        }
        if (end && (stopFlags & AM_SEEKING_PositioningBitsMask))
            stop = *end;
        return S_OK;
    }
    STDMETHODIMP GetPositions(LONGLONG* current, LONGLONG* end) override {
        if (!current || !end)
            return E_POINTER;
        *current = position;
        *end = stop;
        return S_OK;
    }
    STDMETHODIMP GetAvailable(LONGLONG* earliest, LONGLONG* latest) override {
        if (!earliest || !latest)
            return E_POINTER;
        *earliest = 0;
        *latest = 100000000;
        return S_OK;
    }
    STDMETHODIMP SetRate(double value) override {
        ++rateCalls;
        if (!std::isfinite(value) || value <= 0)
            return E_INVALIDARG;
        if (value > 2)
            return E_NOTIMPL;
        rate = value;
        return S_OK;
    }
    STDMETHODIMP GetRate(double* value) override {
        if (!value)
            return E_POINTER;
        *value = rate;
        return S_OK;
    }
    STDMETHODIMP GetPreroll(LONGLONG* value) override {
        if (!value)
            return E_POINTER;
        *value = 1234;
        return S_OK;
    }
};
