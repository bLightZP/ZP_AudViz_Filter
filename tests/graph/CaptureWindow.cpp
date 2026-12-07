// Capture only the fixture HWND, including its child surfaces. Never request a monitor.
#include <windows.h>
#include <d3d11.h>
#include <windows.graphics.capture.interop.h>
#include <windows.graphics.directx.direct3d11.interop.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Graphics.Capture.h>
#include <winrt/Windows.Graphics.DirectX.Direct3D11.h>
#include <vector>
#include <cstdio>

std::vector<unsigned> CaptureFixtureWindow(HWND window, unsigned width, unsigned height) {
    const char* operation = "create capture item";
    try {
        using namespace winrt;
        using namespace winrt::Windows::Graphics::Capture;
        using namespace winrt::Windows::Graphics::DirectX;
        using namespace winrt::Windows::Graphics::DirectX::Direct3D11;
        auto factory = get_activation_factory<GraphicsCaptureItem, IGraphicsCaptureItemInterop>();
        GraphicsCaptureItem item{nullptr};
        check_hresult(factory->CreateForWindow(window, guid_of<GraphicsCaptureItem>(), put_abi(item)));
        operation = "create capture D3D11 device";
        com_ptr<ID3D11Device> device;
        com_ptr<ID3D11DeviceContext> context;
        check_hresult(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr,
                                        D3D11_CREATE_DEVICE_BGRA_SUPPORT, nullptr, 0, D3D11_SDK_VERSION,
                                        device.put(), nullptr, context.put()));
        operation = "wrap capture device";
        com_ptr<::IInspectable> wrapped;
        check_hresult(CreateDirect3D11DeviceFromDXGIDevice(device.as<IDXGIDevice>().get(), wrapped.put()));
        operation = "create frame pool";

        auto pool = Direct3D11CaptureFramePool::CreateFreeThreaded(wrapped.as<IDirect3DDevice>(),
                                                                   DirectXPixelFormat::B8G8R8A8UIntNormalized,
                                                                   2, {int(width), int(height)});
        operation = "create session";
        auto session = pool.CreateCaptureSession(item);
        operation = "start HWND capture";
        session.IsCursorCaptureEnabled(false);
        session.StartCapture();
        operation = "read captured frame";
        Direct3D11CaptureFrame frame{nullptr};
        auto until = GetTickCount64() + 3000;
        while (!frame && GetTickCount64() < until) {
            MSG m;
            while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) {
                TranslateMessage(&m);
                DispatchMessageW(&m);
            }
            frame = pool.TryGetNextFrame();
            if (!frame)
                Sleep(5);
        }
        if (!frame)
            throw std::runtime_error("Windows Graphics Capture returned no fixture frame");
        operation = "read captured texture";
        auto access =
            frame.Surface().as<::Windows::Graphics::DirectX::Direct3D11::IDirect3DDxgiInterfaceAccess>();
        com_ptr<ID3D11Texture2D> texture, staging;
        check_hresult(access->GetInterface(__uuidof(ID3D11Texture2D), texture.put_void()));
        D3D11_TEXTURE2D_DESC desc{};
        texture->GetDesc(&desc);
        if (desc.Width != width || desc.Height != height)
            throw std::runtime_error("capture size mismatch");
        desc.BindFlags = 0;
        desc.MiscFlags = 0;
        desc.Usage = D3D11_USAGE_STAGING;
        desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        check_hresult(device->CreateTexture2D(&desc, nullptr, staging.put()));
        context->CopyResource(staging.get(), texture.get());
        std::vector<unsigned> pixels(width * height);
        D3D11_MAPPED_SUBRESOURCE mapped{};
        check_hresult(context->Map(staging.get(), 0, D3D11_MAP_READ, 0, &mapped));
        for (unsigned y = 0; y < height; ++y)
            memcpy(pixels.data() + y * width, static_cast<const BYTE*>(mapped.pData) + y * mapped.RowPitch,
                   width * 4);
        context->Unmap(staging.get(), 0);
        session.Close();
        pool.Close();
        return pixels;
    } catch (const winrt::hresult_error& e) {
        throw std::runtime_error(std::string(operation) + ": " + winrt::to_string(e.message()));
    }
}
