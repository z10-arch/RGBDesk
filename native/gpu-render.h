#pragma once
#include <d2d1_1.h>
#include <dxgi1_2.h>
#include <d3d11.h>
#include <d3d10.h>

// One D3D11 device for decoding, video processing and desktop presentation.
static ID3D11Device *renderDevice;
static ID3D11DeviceContext *renderContext;
static IDXGISwapChain1 *swapChain;
static ID2D1DeviceContext *drawing;
static ID2D1Bitmap1 *backBuffer;
static ID2D1Bitmap1 *desktopTexture;
static ID2D1Bitmap1 *videoBitmap;
static ID3D11Texture2D *videoTexture;
static ID3D11VideoProcessorEnumerator *videoEnumerator;
static ID3D11VideoProcessor *videoProcessor;
static ID3D11VideoProcessorOutputView *videoOutput;
static bool gpuVideo;
static std::atomic<bool> gpuColor{false};
static unsigned videoWidth,videoHeight;

template<class T> static void releaseGpu(T *&object){
 if(object){object->Release();object=nullptr;}
}
static void releaseVideoTexture(){
 releaseGpu(videoBitmap);releaseGpu(videoOutput);releaseGpu(videoTexture);
 releaseGpu(videoProcessor);releaseGpu(videoEnumerator);
 videoWidth=videoHeight=0;gpuVideo=false;
}
static bool bindBackBuffer(){
 Obj<IDXGISurface> surface;
 if(FAILED(swapChain->GetBuffer(0,IID_PPV_ARGS(&surface.p))))return false;
 auto props=D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_TARGET|D2D1_BITMAP_OPTIONS_CANNOT_DRAW,
     D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM,D2D1_ALPHA_MODE_IGNORE),96,96);
 if(FAILED(drawing->CreateBitmapFromDxgiSurface(surface.p,&props,&backBuffer)))return false;
 drawing->SetTarget(backBuffer);
 return true;
}
static bool initializeGpu(){
 if(FAILED(D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,
   D3D11_CREATE_DEVICE_BGRA_SUPPORT|D3D11_CREATE_DEVICE_VIDEO_SUPPORT,nullptr,0,
   D3D11_SDK_VERSION,&renderDevice,nullptr,&renderContext)))return false;
 Obj<ID3D10Multithread> mt;
 if(SUCCEEDED(renderContext->QueryInterface(IID_PPV_ARGS(&mt.p))))mt.p->SetMultithreadProtected(TRUE);
 Obj<IDXGIDevice> dxgi;Obj<IDXGIAdapter> adapter;Obj<IDXGIFactory2> dxgiFactory;
 Obj<ID2D1Factory1> gpuFactory;Obj<ID2D1Device> d2dDevice;
 if(FAILED(renderDevice->QueryInterface(IID_PPV_ARGS(&dxgi.p))) ||
    FAILED(dxgi.p->GetAdapter(&adapter.p)) ||
    FAILED(adapter.p->GetParent(IID_PPV_ARGS(&dxgiFactory.p))) ||
    FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_MULTI_THREADED,&gpuFactory.p)) ||
    FAILED(gpuFactory.p->CreateDevice(dxgi.p,&d2dDevice.p)) ||
    FAILED(d2dDevice.p->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE,&drawing)))return false;
 drawing->SetDpi(96,96);
 drawing->SetUnitMode(D2D1_UNIT_MODE_PIXELS);
 DXGI_SWAP_CHAIN_DESC1 desc={};
 desc.Format=DXGI_FORMAT_B8G8R8A8_UNORM;desc.SampleDesc.Count=1;
 desc.BufferUsage=DXGI_USAGE_RENDER_TARGET_OUTPUT;desc.BufferCount=2;
 desc.SwapEffect=DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
 desc.Scaling=DXGI_SCALING_STRETCH;
 if(FAILED(dxgiFactory.p->CreateSwapChainForHwnd(renderDevice,win,&desc,nullptr,nullptr,&swapChain)))return false;
 dxgiFactory.p->MakeWindowAssociation(win,DXGI_MWA_NO_ALT_ENTER);
 Obj<IDXGIDevice1> latencyDevice;
 if(SUCCEEDED(dxgi.p->QueryInterface(IID_PPV_ARGS(&latencyDevice.p))))latencyDevice.p->SetMaximumFrameLatency(1);
 return bindBackBuffer();
}
static bool setupVideoTexture(){
 const unsigned w=W,h=H;
 if(videoTexture&&videoWidth==w&&videoHeight==h)return true;
 releaseVideoTexture();
 Obj<ID3D11VideoDevice> device;
 if(FAILED(renderDevice->QueryInterface(IID_PPV_ARGS(&device.p))))return false;
 D3D11_VIDEO_PROCESSOR_CONTENT_DESC content={};
 content.InputFrameFormat=D3D11_VIDEO_FRAME_FORMAT_PROGRESSIVE;
 content.InputFrameRate={60,1};content.OutputFrameRate={60,1};
 content.InputWidth=w;content.InputHeight=h;content.OutputWidth=w;content.OutputHeight=h;
 content.Usage=D3D11_VIDEO_USAGE_OPTIMAL_SPEED;
 if(FAILED(device.p->CreateVideoProcessorEnumerator(&content,&videoEnumerator)) ||
    FAILED(device.p->CreateVideoProcessor(videoEnumerator,0,&videoProcessor)))return false;
 D3D11_TEXTURE2D_DESC desc={};
 desc.Width=w;desc.Height=h;desc.MipLevels=1;desc.ArraySize=1;
 desc.Format=DXGI_FORMAT_B8G8R8A8_UNORM;desc.SampleDesc.Count=1;
 desc.Usage=D3D11_USAGE_DEFAULT;desc.BindFlags=D3D11_BIND_RENDER_TARGET|D3D11_BIND_SHADER_RESOURCE;
 if(FAILED(renderDevice->CreateTexture2D(&desc,nullptr,&videoTexture)))return false;
 D3D11_VIDEO_PROCESSOR_OUTPUT_VIEW_DESC view={};
 view.ViewDimension=D3D11_VPOV_DIMENSION_TEXTURE2D;
 if(FAILED(device.p->CreateVideoProcessorOutputView(videoTexture,videoEnumerator,&view,&videoOutput)))return false;
 Obj<IDXGISurface> surface;
 if(FAILED(videoTexture->QueryInterface(IID_PPV_ARGS(&surface.p))))return false;
 auto props=D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_NONE,
      D2D1::PixelFormat(desc.Format,D2D1_ALPHA_MODE_IGNORE),96,96);
 if(FAILED(drawing->CreateBitmapFromDxgiSurface(surface.p,&props,&videoBitmap)))return false;
 videoWidth=w;videoHeight=h;return true;
}
static bool convertVideoGpu(ID3D11Texture2D *surface,UINT subresource){
 if(!drawing||!backBuffer||!renderDevice)return false;
 Obj<ID3D11Device> owner;surface->GetDevice(&owner.p);
 if(owner.p!=renderDevice)return false;
 AcquireSRWLockExclusive(&guard);
 bool ok=false;
 if(setupVideoTexture()){
  Obj<ID3D11VideoDevice> device;Obj<ID3D11VideoContext> context;
  if(SUCCEEDED(renderDevice->QueryInterface(IID_PPV_ARGS(&device.p))) &&
     SUCCEEDED(renderContext->QueryInterface(IID_PPV_ARGS(&context.p)))){
   D3D11_TEXTURE2D_DESC desc;surface->GetDesc(&desc);
   D3D11_VIDEO_PROCESSOR_INPUT_VIEW_DESC in={};
   in.ViewDimension=D3D11_VPIV_DIMENSION_TEXTURE2D;
   in.Texture2D.ArraySlice=subresource/desc.MipLevels;
   in.Texture2D.MipSlice=subresource%desc.MipLevels;
   Obj<ID3D11VideoProcessorInputView> view;
   if(SUCCEEDED(device.p->CreateVideoProcessorInputView(surface,videoEnumerator,&in,&view.p))){
    RECT rect={0,0,W,H};
    D3D11_VIDEO_PROCESSOR_COLOR_SPACE source={},dest={};
    source.YCbCr_Matrix=1;source.Nominal_Range=D3D11_VIDEO_PROCESSOR_NOMINAL_RANGE_16_235; // BT.709, studio range
    dest.RGB_Range=0;dest.Nominal_Range=D3D11_VIDEO_PROCESSOR_NOMINAL_RANGE_0_255; // full RGB
    context.p->VideoProcessorSetStreamColorSpace(videoProcessor,0,&source);
    context.p->VideoProcessorSetOutputColorSpace(videoProcessor,&dest);
    context.p->VideoProcessorSetStreamFrameFormat(videoProcessor,0,D3D11_VIDEO_FRAME_FORMAT_PROGRESSIVE);
    context.p->VideoProcessorSetStreamSourceRect(videoProcessor,0,TRUE,&rect);
    context.p->VideoProcessorSetStreamDestRect(videoProcessor,0,TRUE,&rect);
    context.p->VideoProcessorSetOutputTargetRect(videoProcessor,TRUE,&rect);
    D3D11_VIDEO_PROCESSOR_STREAM stream={};stream.Enable=TRUE;stream.pInputSurface=view.p;
    ok=SUCCEEDED(context.p->VideoProcessorBlt(videoProcessor,videoOutput,0,1,&stream));
   }
  }
 }
 if(ok){gpuVideo=true;gpuColor=true;}
 else {gpuVideo=false;gpuColor=false;}
 ReleaseSRWLockExclusive(&guard);
 return ok;
}
static void resizeGpu(UINT w,UINT h){
 if(!drawing||!swapChain||!w||!h)return;
 AcquireSRWLockExclusive(&guard);
 drawing->SetTarget(nullptr);releaseGpu(backBuffer);
 if(SUCCEEDED(swapChain->ResizeBuffers(0,w,h,DXGI_FORMAT_UNKNOWN,0)))bindBackBuffer();
 ReleaseSRWLockExclusive(&guard);
}
static bool paintGpu(D2D1_RECT_F dest){
 if(!drawing||!backBuffer)return false;
 AcquireSRWLockExclusive(&guard);
 if(!gpuVideo){
  if(desktopTexture && (desktopTexture->GetPixelSize().width!=UINT(W)||desktopTexture->GetPixelSize().height!=UINT(H)))releaseGpu(desktopTexture);
  if(!desktopTexture){
   auto props=D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_NONE,
     D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM,D2D1_ALPHA_MODE_IGNORE),96,96);
   drawing->CreateBitmap(D2D1::SizeU(W,H),nullptr,0,&props,&desktopTexture);
   dirty={0,0,W,H};
  }
  if(desktopTexture&&!IsRectEmpty(&dirty)){
   D2D1_RECT_U region={UINT(dirty.left),UINT(dirty.top),UINT(dirty.right),UINT(dirty.bottom)};
   if(SUCCEEDED(desktopTexture->CopyFromMemory(&region,pixels[dirty.top]+dirty.left*4,MAX_W*4)))SetRectEmpty(&dirty);
  }
 }
 drawing->BeginDraw();drawing->Clear(D2D1::ColorF(0u));
 auto image=gpuVideo?videoBitmap:desktopTexture;
 if(image){
  auto filter=(std::abs((dest.right-dest.left)-W.load())<0.01f&&std::abs((dest.bottom-dest.top)-H.load())<0.01f)?
   D2D1_BITMAP_INTERPOLATION_MODE_NEAREST_NEIGHBOR:D2D1_BITMAP_INTERPOLATION_MODE_LINEAR;
  drawing->DrawBitmap(image,dest,1.0,filter);
 }
 HRESULT hr=drawing->EndDraw();
 ReleaseSRWLockExclusive(&guard);
 if(SUCCEEDED(hr))swapChain->Present(1,0);
 return true;
}
