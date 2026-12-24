#pragma once
#include <mfapi.h>
#include <mfidl.h>
#include <mftransform.h>
#include <mferror.h>
#include <wmcodecdsp.h>
#include <d3d11.h>

static const GUID rgbH264Decoder={0x62ce7e72,0x4c71,0x4d20,{0xb1,0x5d,0x45,0x28,0x31,0xa8,0x7d,0x9d}};
static IMFTransform *decoder=nullptr;
static ID3D11Device *decodeDevice=nullptr;
static ID3D11DeviceContext *decodeContext=nullptr;
static IMFDXGIDeviceManager *deviceManager=nullptr;
static ID3D11Texture2D *staging=nullptr;
static bool videoStarted=false;
static bool decoderHevc=false;
static std::atomic<bool> hevcAvailable{false};
static LONGLONG sampleTime=0;
static std::atomic<unsigned> videoFrames{0};
static std::atomic<bool> gpuDecoded{false};

static void releaseDecoder(){
 if(decoder){decoder->Release();decoder=nullptr;}
 if(staging){staging->Release();staging=nullptr;}
 if(deviceManager){deviceManager->Release();deviceManager=nullptr;}
 if(decodeContext){decodeContext->Release();decodeContext=nullptr;}
 if(decodeDevice){decodeDevice->Release();decodeDevice=nullptr;}
 videoStarted=false;
}
static bool outputType(){
 for(DWORD i=0;;i++){
  Obj<IMFMediaType> type;
  if(FAILED(decoder->GetOutputAvailableType(0,i,&type.p)))return false;
  GUID subtype;
  if(SUCCEEDED(type.p->GetGUID(MF_MT_SUBTYPE,&subtype)) && subtype==MFVideoFormat_NV12
     && SUCCEEDED(decoder->SetOutputType(0,type.p,0)))return true;
 }
}
static bool createHevc(IMFTransform **out){
 MFT_REGISTER_TYPE_INFO type={MFMediaType_Video,MFVideoFormat_HEVC};
 IMFActivate **activations=nullptr;UINT32 count=0;
 HRESULT hr=MFTEnumEx(MFT_CATEGORY_VIDEO_DECODER,MFT_ENUM_FLAG_SYNCMFT|MFT_ENUM_FLAG_LOCALMFT|MFT_ENUM_FLAG_SORTANDFILTER,&type,nullptr,&activations,&count);
 bool ok=false;
 if(SUCCEEDED(hr))for(UINT32 i=0;i<count;i++){
  if(!ok && SUCCEEDED(activations[i]->ActivateObject(IID_PPV_ARGS(out))))ok=true;
  activations[i]->Release();
 }
 CoTaskMemFree(activations);
 return ok;
}
static bool openDecoder(bool hardware,bool hevc){
 releaseDecoder();
 if(hevc){if(!createHevc(&decoder))return false;}
 else if(FAILED(CoCreateInstance(rgbH264Decoder,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&decoder))))return false;
 decoderHevc=hevc;
 Obj<IMFAttributes> attrs;
 if(SUCCEEDED(decoder->GetAttributes(&attrs.p))){
  attrs.p->SetUINT32(MF_LOW_LATENCY,TRUE);
  UINT32 aware=0;
  if(hardware && SUCCEEDED(attrs.p->GetUINT32(MF_SA_D3D11_AWARE,&aware))&&aware){
   UINT token;
   if(renderDevice&&drawing&&backBuffer){
    renderDevice->AddRef();decodeDevice=renderDevice;
    renderContext->AddRef();decodeContext=renderContext;
   }
   HRESULT deviceResult=decodeDevice?S_OK:D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,D3D11_CREATE_DEVICE_VIDEO_SUPPORT|D3D11_CREATE_DEVICE_BGRA_SUPPORT,nullptr,0,D3D11_SDK_VERSION,&decodeDevice,nullptr,&decodeContext);
   if(SUCCEEDED(deviceResult) &&
      SUCCEEDED(MFCreateDXGIDeviceManager(&token,&deviceManager)) &&
      SUCCEEDED(deviceManager->ResetDevice(decodeDevice,token))){
    Obj<ID3D10Multithread> mt;
    if(SUCCEEDED(decodeContext->QueryInterface(IID_PPV_ARGS(&mt.p))))mt.p->SetMultithreadProtected(TRUE);
    decoder->ProcessMessage(MFT_MESSAGE_SET_D3D_MANAGER,(ULONG_PTR)deviceManager);
   }
  }
 }
 Obj<IMFMediaType> input;
 if(FAILED(MFCreateMediaType(&input.p)))return false;
 input.p->SetGUID(MF_MT_MAJOR_TYPE,MFMediaType_Video);
 input.p->SetGUID(MF_MT_SUBTYPE,hevc?MFVideoFormat_HEVC:MFVideoFormat_H264);
 MFSetAttributeSize(input.p,MF_MT_FRAME_SIZE,W,H);
 MFSetAttributeRatio(input.p,MF_MT_FRAME_RATE,60,1);
 input.p->SetUINT32(MF_MT_INTERLACE_MODE,MFVideoInterlace_Progressive);
 if(FAILED(decoder->SetInputType(0,input.p,0))||!outputType())return false;
 decoder->ProcessMessage(MFT_MESSAGE_NOTIFY_BEGIN_STREAMING,0);
 decoder->ProcessMessage(MFT_MESSAGE_NOTIFY_START_OF_STREAM,0);
 videoStarted=true; sampleTime=0;return true;
}
static unsigned char clamp8(int x){return (unsigned char)std::max(0,std::min(255,x));}
static void nv12ToDesktop(const BYTE *y,const BYTE *uv,unsigned stride){
 AcquireSRWLockExclusive(&guard);
 gpuVideo=false;gpuColor=false;
 for(int j=0;j<H;j++){
  BYTE *dst=pixels[j];
  for(int i=0;i<W;i++){
   int l=298*std::max(0,int(y[j*stride+i])-16),
       u=int(uv[(j/2)*stride+(i&~1)])-128,v=int(uv[(j/2)*stride+(i&~1)+1])-128;
   dst[i*4]=clamp8((l+541*u+128)>>8);
   dst[i*4+1]=clamp8((l-55*u-136*v+128)>>8);
   dst[i*4+2]=clamp8((l+459*v+128)>>8);dst[i*4+3]=255;
  }
 }
 dirty={0,0,W,H};
 ReleaseSRWLockExclusive(&guard);
 videoFrames++;
}
static bool displaySample(IMFSample *sample){
 Obj<IMFMediaBuffer> media;
 if(FAILED(sample->GetBufferByIndex(0,&media.p)))return false;
 Obj<IMFDXGIBuffer> dxgi;
 if(decodeContext&&SUCCEEDED(media.p->QueryInterface(IID_PPV_ARGS(&dxgi.p)))){
  Obj<ID3D11Texture2D> surface; UINT index;
  if(FAILED(dxgi.p->GetResource(IID_PPV_ARGS(&surface.p)))||FAILED(dxgi.p->GetSubresourceIndex(&index)))return false;
  D3D11_TEXTURE2D_DESC desc;surface.p->GetDesc(&desc);
  if(desc.Format!=DXGI_FORMAT_NV12)return false;
  if(convertVideoGpu(surface.p,index)){gpuDecoded=true;videoFrames++;return true;}
  if(!staging){
   desc.ArraySize=1;desc.MipLevels=1;desc.Usage=D3D11_USAGE_STAGING;
   desc.BindFlags=0;desc.CPUAccessFlags=D3D11_CPU_ACCESS_READ;desc.MiscFlags=0;
   if(FAILED(decodeDevice->CreateTexture2D(&desc,nullptr,&staging)))return false;
  }
  decodeContext->CopySubresourceRegion(staging,0,0,0,0,surface.p,index,nullptr);
  D3D11_MAPPED_SUBRESOURCE map;
  if(FAILED(decodeContext->Map(staging,0,D3D11_MAP_READ,0,&map)))return false;
  const BYTE *base=(const BYTE*)map.pData;
  nv12ToDesktop(base,base+desc.Height*map.RowPitch,map.RowPitch);
  decodeContext->Unmap(staging,0);gpuDecoded=true;return true;
 }
 Obj<IMFMediaBuffer> contiguous;
 if(FAILED(sample->ConvertToContiguousBuffer(&contiguous.p)))return false;
 BYTE *raw;DWORD len;
 if(FAILED(contiguous.p->Lock(&raw,nullptr,&len)))return false;
 unsigned stride=W;
 Obj<IMFMediaType> output;
 if(SUCCEEDED(decoder->GetOutputCurrentType(0,&output.p))){
  UINT32 value;
  if(SUCCEEDED(output.p->GetUINT32(MF_MT_DEFAULT_STRIDE,&value))&&value>=UINT(W)&&value<UINT(W)*2)stride=value;
 }
 bool ok=len>=size_t(stride)*H*3/2;
 if(ok){nv12ToDesktop(raw,raw+size_t(stride)*H,stride);gpuDecoded=false;}
 contiguous.p->Unlock();
 return ok;
}
static bool drainDecoder(){
 for(;;){
  MFT_OUTPUT_STREAM_INFO info{};
  if(FAILED(decoder->GetOutputStreamInfo(0,&info)))return false;
  Obj<IMFSample> supplied;
  if(!(info.dwFlags&(MFT_OUTPUT_STREAM_PROVIDES_SAMPLES|MFT_OUTPUT_STREAM_CAN_PROVIDE_SAMPLES))){
   Obj<IMFMediaBuffer> buffer;
   if(FAILED(MFCreateSample(&supplied.p))||FAILED(MFCreateMemoryBuffer(std::max<DWORD>(info.cbSize,W*H*3/2),&buffer.p))||FAILED(supplied.p->AddBuffer(buffer.p)))return false;
  }
  MFT_OUTPUT_DATA_BUFFER out{};out.pSample=supplied.p;
  DWORD status;
  HRESULT hr=decoder->ProcessOutput(0,1,&out,&status);
  if(out.pEvents)out.pEvents->Release();
  Obj<IMFSample> owned;if(out.pSample!=supplied.p)owned.p=out.pSample;
  if(hr==MF_E_TRANSFORM_NEED_MORE_INPUT)return true;
  if(hr==MF_E_TRANSFORM_STREAM_CHANGE){if(!outputType())return false;continue;}
  if(FAILED(hr)||!out.pSample||!displaySample(out.pSample))return false;
 }
}
static bool feedAvc(const BYTE *data,DWORD len,bool hevc){
 if(videoStarted&&decoderHevc!=hevc)releaseDecoder();
 if(!videoStarted && !openDecoder(true,hevc) && !openDecoder(false,hevc)){releaseDecoder();return false;}
 Obj<IMFSample> sample;Obj<IMFMediaBuffer> buffer;
 if(FAILED(MFCreateSample(&sample.p))||FAILED(MFCreateMemoryBuffer(len,&buffer.p)))return false;
 BYTE *dest;
 if(FAILED(buffer.p->Lock(&dest,nullptr,nullptr)))return false;
 memcpy(dest,data,len);buffer.p->Unlock();buffer.p->SetCurrentLength(len);
 sample.p->AddBuffer(buffer.p);sample.p->SetSampleTime(sampleTime);sample.p->SetSampleDuration(166667);sampleTime+=166667;
 HRESULT hr=decoder->ProcessInput(0,sample.p,0);
 if(hr==MF_E_NOTACCEPTING){if(!drainDecoder())return false;hr=decoder->ProcessInput(0,sample.p,0);}
 return SUCCEEDED(hr)&&drainDecoder();
}
