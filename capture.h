#pragma once
#define NOMINMAX
#include <windows.h>
#include <dwmapi.h>
#include <d3d11.h>
#include <windows.graphics.capture.interop.h>
#include <windows.graphics.directx.direct3d11.interop.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Graphics.Capture.h>
#include <winrt/Windows.Graphics.DirectX.Direct3D11.h>
#include <vector>
#include <string>
#include <cstdio>
#include <algorithm>

using namespace winrt;
using namespace winrt::Windows::Graphics::Capture;
using namespace winrt::Windows::Graphics::DirectX;
struct Pixel { BYTE b,g,r,a; };
struct Frame { int w=0,h=0; std::vector<Pixel> data; };

struct Capture {
    com_ptr<ID3D11Device> device;
    com_ptr<ID3D11DeviceContext> context;
    com_ptr<ID3D11Texture2D> staging;
    GraphicsCaptureItem item{nullptr};
    Direct3D11CaptureFramePool pool{nullptr};
    GraphicsCaptureSession session{nullptr};

    explicit Capture(HWND hwnd) {
        auto factory = get_activation_factory<GraphicsCaptureItem, IGraphicsCaptureItemInterop>();
        check_hresult(factory->CreateForWindow(hwnd, guid_of<GraphicsCaptureItem>(), put_abi(item)));
        check_hresult(D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,
            D3D11_CREATE_DEVICE_BGRA_SUPPORT,nullptr,0,D3D11_SDK_VERSION,
            device.put(),nullptr,context.put()));
        com_ptr<::IInspectable> wrapped;
        check_hresult(CreateDirect3D11DeviceFromDXGIDevice(device.as<IDXGIDevice>().get(), wrapped.put()));
        pool=Direct3D11CaptureFramePool::CreateFreeThreaded(wrapped.as<Direct3D11::IDirect3DDevice>(),
            DirectXPixelFormat::B8G8R8A8UIntNormalized,2,item.Size());
        session=pool.CreateCaptureSession(item);
        session.IsCursorCaptureEnabled(false);
        session.StartCapture();
    }
    ~Capture() {
        try { if(session) session.Close(); } catch(...) {}
        try { if(pool) pool.Close(); } catch(...) {}
    }
    bool read(Frame& f) {
        auto frame=pool.TryGetNextFrame();
        if(!frame) return false;
        if(auto next=pool.TryGetNextFrame()) frame=std::move(next);
        auto size=frame.ContentSize();
        auto access=frame.Surface().as<::Windows::Graphics::DirectX::Direct3D11::IDirect3DDxgiInterfaceAccess>();
        com_ptr<ID3D11Texture2D> texture;
        check_hresult(access->GetInterface(guid_of<ID3D11Texture2D>(),texture.put_void()));
        D3D11_TEXTURE2D_DESC desc{};
        texture->GetDesc(&desc);
        if(size.Width!=int(desc.Width)||size.Height!=int(desc.Height)||size.Width<=0||size.Height<=0)
            throw hresult_error(E_CHANGED_STATE);
        if(!staging) {
            desc.Usage=D3D11_USAGE_STAGING;
            desc.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
            desc.BindFlags=desc.MiscFlags=0;
            check_hresult(device->CreateTexture2D(&desc,nullptr,staging.put()));
        }
        f.w=size.Width; f.h=size.Height; f.data.resize(size_t(f.w)*f.h);
        context->CopyResource(staging.get(),texture.get());
        D3D11_MAPPED_SUBRESOURCE map{};
        check_hresult(context->Map(staging.get(),0,D3D11_MAP_READ,0,&map));
        for(int y=0;y<f.h;++y)
            memcpy(f.data.data()+y*f.w,(BYTE*)map.pData+y*map.RowPitch,f.w*sizeof(Pixel));
        context->Unmap(staging.get(),0);
        return true;
    }
};
