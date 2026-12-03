#pragma once
#include <dshow.h>
namespace zp {
HRESULT CopySample(IMediaSample* source, IMediaSample* destination) noexcept;
}
