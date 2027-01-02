#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <mmsystem.h>
#include <d2d1.h>
#include <wincodec.h>
#include <cstdio>
#include <vector>
#include <atomic>
#include <cmath>
#include <commctrl.h>
#include "wire.h"
#include "connect-ui.h"
static ConnectSettings session;
constexpr int MAX_W=3840,MAX_H=2160;
static void emit(int type,int a,int b,const char *key);
std::atomic<int> W{1920},H{1080};
HWND win;
#include "session-bar.h"
SOCKET sock=INVALID_SOCKET;
SRWLOCK sendGuard=SRWLOCK_INIT;
std::atomic<bool> quitting{false};
std::atomic<bool> ready(false);
SRWLOCK guard=SRWLOCK_INIT;
RECT dirty={0,0,1920,1080};
bool exactMode=true, actualPixels=true;
std::atomic<bool> preferHevc{false};
enum Profile {Auto, Extreme, Balanced, Efficient};
static const char *profileNames[]={"Auto","Extreme","Balanced","Efficient"};
static std::atomic<int> selectedProfile{Auto}, actualProfile{Balanced};
static std::atomic<int> profileTargetKbps{0},profileMaxFps{45};
static std::atomic<bool> profileAvailable{false};
static std::atomic<bool> viewportAvailable{false};
static int wheelSpeed=0;
static const int wheelPixels[]={36,60,120};
static const char *wheelNames[]={"Slow","Normal","Fast"};
static double wheelX=0,wheelY=0;
constexpr UINT menuProfile=0x5100,menuScroll=0x5120;
static HMENU profileMenu,wheelMenu;

std::atomic<ULONGLONG> presentAt{0};
unsigned char pixels[MAX_H][MAX_W*4];
ID2D1Factory *factory;
ID2D1HwndRenderTarget *target;
ID2D1Bitmap *bitmap;
IWICImagingFactory *wic;
HWAVEOUT audio;
struct Chunk{WAVEHDR header; char pcm[3840];} chunks[24];
static int64_t clockOffset=INT64_MAX;
static uint64_t lastVideoStamp;
static void observeTimestamp(uint64_t stamp){
 if(!stamp)return;
 int64_t offset=(int64_t)GetTickCount64()-(int64_t)stamp;
 if(clockOffset==INT64_MAX||offset<clockOffset){clockOffset=offset;return;}
 // Follow slow clock drift so video timing stays aligned without discarding audio.
 if(offset>clockOffset+30)clockOffset+=(offset-clockOffset+7)/8;
}
void play(char *data,uint64_t stamp){
 if(!audio)return;
 observeTimestamp(stamp);
 int queued=0;
 for(auto &c:chunks)if(c.header.dwFlags&WHDR_INQUEUE)queued++;
 // 24 x 20 ms buffers. Drop a chunk only when every buffer is still playing.
 if(queued>=(int)(sizeof chunks/sizeof chunks[0]))return;
 for(auto &c:chunks){
  auto &h=c.header;
  if(h.dwFlags&WHDR_INQUEUE)continue;
  if(!(h.dwFlags&WHDR_PREPARED)){
   h.lpData=c.pcm;h.dwBufferLength=sizeof c.pcm;
   if(waveOutPrepareHeader(audio,&h,sizeof h))return;
  }
  memcpy(c.pcm,data,sizeof c.pcm);
  waveOutWrite(audio,&h,sizeof h);return;
 }
}
bool receive(void *buf,int n){
 char *p=(char*)buf;
 while(n){int k=recv(sock,p,n,0);if(k<=0)return false;p+=k;n-=k;}
 return true;
}
template<class T> struct Obj{
 T *p=nullptr;
 ~Obj(){if(p)p->Release();}
};
#include "gpu-render.h"
#include "avc-client.h"
static bool decodeRuns(Packet q,const BYTE *data){
 if(q.bytes%5)return false;
 size_t total=size_t(q.w)*q.h,i=0;
 for(size_t n=0;n<q.bytes;n+=5){
  unsigned run=data[n]|(unsigned(data[n+1])<<8);
  if(!run||run>total-i)return false;
  i+=run;
 }
 if(i!=total)return false;
 AcquireSRWLockExclusive(&guard);
 gpuVideo=false;gpuColor=false;gpuDecoded=false;i=0;
 for(size_t n=0;n<q.bytes;n+=5){
  unsigned run=data[n]|(unsigned(data[n+1])<<8);
  uint32_t pixel=uint32_t(data[n+2])|(uint32_t(data[n+3])<<8)|(uint32_t(data[n+4])<<16)|0xff000000u;
  while(run--){
   memcpy(pixels[q.y+i/q.w]+4*(q.x+i%q.w),&pixel,4);i++;
  }
 }
 RECT region={LONG(q.x),LONG(q.y),LONG(q.x+q.w),LONG(q.y+q.h)};
 UnionRect(&dirty,&dirty,&region);ReleaseSRWLockExclusive(&guard);
 return true;
}
bool decode(Packet q,BYTE *data){
 if(q.type==10)return decodeRuns(q,data);
 Obj<IWICStream> stream; Obj<IWICBitmapDecoder> decoder;
 Obj<IWICBitmapFrameDecode> frame; Obj<IWICFormatConverter> converter;
 UINT w,h;
 if(FAILED(wic->CreateStream(&stream.p)) ||
    FAILED(stream.p->InitializeFromMemory(data,q.bytes)) ||
    FAILED(wic->CreateDecoderFromStream(stream.p,nullptr,WICDecodeMetadataCacheOnDemand,&decoder.p)) ||
    FAILED(decoder.p->GetFrame(0,&frame.p)) || FAILED(frame.p->GetSize(&w,&h)) ||
    w!=q.w || h!=q.h || FAILED(wic->CreateFormatConverter(&converter.p)) ||
    FAILED(converter.p->Initialize(frame.p,GUID_WICPixelFormat32bppBGRA,WICBitmapDitherTypeNone,nullptr,0,WICBitmapPaletteTypeCustom)))return false;
 static std::vector<BYTE> temp;
 temp.resize(w*h*4);
 if(FAILED(converter.p->CopyPixels(nullptr,w*4,temp.size(),temp.data())))return false;
 AcquireSRWLockExclusive(&guard);
 gpuVideo=false;gpuColor=false;gpuDecoded=false;
 for(UINT j=0;j<h;j++)memcpy(pixels[q.y+j]+4*q.x,temp.data()+j*w*4,w*4);
 RECT region={LONG(q.x),LONG(q.y),LONG(q.x+q.w),LONG(q.y+q.h)};
 UnionRect(&dirty,&dirty,&region);
 ReleaseSRWLockExclusive(&guard);
 return true;
}
DWORD WINAPI network(void*){
 CoInitializeEx(nullptr,COINIT_MULTITHREADED);
 if(FAILED(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&wic))))return 1;
 WAVEFORMATEX format={WAVE_FORMAT_PCM,2,48000,192000,4,16,0};
 waveOutOpen(&audio,WAVE_MAPPER,&format,0,0,CALLBACK_NULL);
 char key[33]={};
 memcpy(key,session.key,32);
 in_addr serverAddress{};
 if(!resolveHost(session.host,&serverAddress)){PostMessage(win,WM_APP,2,0);return 1;}
 bool mfAvailable=SUCCEEDED(MFStartup(MF_VERSION,MFSTARTUP_FULL));
 if(mfAvailable){Obj<IMFTransform> probe;hevcAvailable=createHevc(&probe.p);}
 bool first=true;
 while(!quitting){
  if(!first)PostMessage(win,WM_APP+2,0,0);
  clockOffset=INT64_MAX;lastVideoStamp=0;profileAvailable=false;viewportAvailable=false;
  int port=session.port;
  sockaddr_in addr={};addr.sin_family=AF_INET;addr.sin_port=htons(u_short(port));
 addr.sin_addr=serverAddress;
 bool handedOff=first&&session.socket!=INVALID_SOCKET;
 if(handedOff){sock=session.socket;session.socket=INVALID_SOCKET;}
 else sock=socket(AF_INET,SOCK_STREAM,0);
 first=false;
 if(sock==INVALID_SOCKET){Sleep(1200);continue;}
 DWORD receiveTimeout=10000,sendTimeout=2000;
 setsockopt(sock,SOL_SOCKET,SO_RCVTIMEO,(char*)&receiveTimeout,sizeof receiveTimeout);
 setsockopt(sock,SOL_SOCKET,SO_SNDTIMEO,(char*)&sendTimeout,sizeof sendTimeout);
 int one=1;
 setsockopt(sock,SOL_SOCKET,SO_KEEPALIVE,(char*)&one,sizeof one);
 setsockopt(sock,IPPROTO_TCP,TCP_NODELAY,(char*)&one,sizeof one);
 int receiveBuffer=1024*1024;
 setsockopt(sock,SOL_SOCKET,SO_RCVBUF,(char*)&receiveBuffer,sizeof receiveBuffer);
 if(handedOff||(connect(sock,(sockaddr*)&addr,sizeof addr)==0 && send(sock,key,32,0)==32)){
  MONITORINFO mi={sizeof mi};
  GetMonitorInfo(MonitorFromWindow(win,MONITOR_DEFAULTTONEAREST),&mi);
  RECT viewport;GetClientRect(win,&viewport);
  int vw=viewport.right&~1,vh=viewport.bottom&~1;
  if(vw<800||vh<600||vw>MAX_W||vh>MAX_H){vw=mi.rcMonitor.right-mi.rcMonitor.left;vh=mi.rcMonitor.bottom-mi.rcMonitor.top;}
  Input hello={7,vw,vh,{}};
  UINT dpi=96;
  using DpiFn=UINT(WINAPI*)(HWND);
  auto getDpi=(DpiFn)GetProcAddress(GetModuleHandleA("user32.dll"),"GetDpiForWindow");
  if(getDpi)dpi=getDpi(win);
  bool avcAvailable=mfAvailable;
  snprintf(hello.key,sizeof hello.key,"%u,frames%s%s,rle,modes",dpi,avcAvailable?",avc":"",hevcAvailable?",hevc":"");
  if(send(sock,(char*)&hello,sizeof hello,0)!=sizeof hello){closesocket(sock);sock=INVALID_SOCKET;Sleep(1000);continue;}
  Packet q;std::vector<BYTE> buf;
  unsigned long long byteCount=0;unsigned presented=0;
  while(receive(&q,sizeof q)){
   if(!q.bytes||q.bytes>10000000)break;
   buf.resize(q.bytes);if(!receive(buf.data(),q.bytes))break;
   byteCount+=q.bytes+sizeof q;
   if(q.type==4 && q.bytes==1 && q.w>=800 && q.w<=MAX_W && q.h>=600 && q.h<=MAX_H){
    viewportAvailable=buf[0]==2;
    if(q.w!=UINT(W)||q.h!=UINT(H)){
     releaseDecoder();
     AcquireSRWLockExclusive(&guard);
     W=q.w;H=q.h;gpuVideo=false;gpuColor=false;gpuDecoded=false;
     memset(pixels,0,sizeof pixels);dirty={0,0,W,H};
     ReleaseSRWLockExclusive(&guard);
    }
    continue;
   }
   if(q.type==11 && q.bytes==1 && q.x<=Efficient && q.y>=Extreme && q.y<=Efficient){
    bool changed=!profileAvailable||actualProfile!=int(q.y);
    profileAvailable=true;actualProfile=q.y;profileMaxFps=q.w;profileTargetKbps=q.h;
    if(changed){
     char label[160];snprintf(label,sizeof label,"RGBDesk | %s%s%s | target %u FPS | %u kbps",profileNames[selectedProfile],selectedProfile==Auto?" / ":"",selectedProfile==Auto?profileNames[actualProfile]:"",q.w,q.h);
     SetWindowTextA(win,label);
    }
    continue;
   }
   if(q.type==5 && q.bytes==1){
    lastVideoStamp=(uint64_t(q.y)<<32)|q.x;observeTimestamp(lastVideoStamp);
    // A short shared-clock playout buffer for video, immediate desktop updates.
    ULONGLONG nowLocal=GetTickCount64();
    int64_t targetTime=lastVideoStamp&&clockOffset!=INT64_MAX&&videoStarted?
       (int64_t)lastVideoStamp+clockOffset+40:(int64_t)nowLocal;
    presentAt=(ULONGLONG)std::max<int64_t>((int64_t)nowLocal,std::min<int64_t>(targetTime,(int64_t)nowLocal+40));
    PostMessage(win,WM_APP+3,0,0);presented++;
    static ULONGLONG last=GetTickCount64();
    ULONGLONG now=GetTickCount64();
    static unsigned previous=0;
    if(now-last>=1000){
     unsigned count=videoFrames.load();
     char title[256];
     snprintf(title,sizeof title,"RGBDesk | %s%s%s | %dx%d | %s %.1f fps | %.1f Mbps | %s",profileNames[selectedProfile],selectedProfile==Auto?"/":"",selectedProfile==Auto?profileNames[actualProfile]:"",W.load(),H.load(),decoderHevc?"HEVC":"AVC",(count-previous)*1000.0/(now-last),byteCount*0.008/(now-last),gpuColor?"GPU decode + color":gpuDecoded?"GPU decoder / CPU color":"CPU / desktop");
     SetWindowTextA(win,title);last=now;previous=count;byteCount=0;presented=0;
    }
    continue;
   }
   if(q.type==3 && q.bytes==3840){play((char*)buf.data(),(uint64_t(q.y)<<32)|q.x);continue;}
   if((q.type==6||q.type==9) && q.w==W && q.h==H){
    if(!avcAvailable||!feedAvc(buf.data(),q.bytes,q.type==9)){
     releaseDecoder();
     if(q.type==9){hevcAvailable=false;emit(10,0,0,"");}
     else {avcAvailable=false;emit(8,0,0,"");}
    }
    continue;
   }
   if(videoStarted)releaseDecoder();
   if((q.type!=1&&q.type!=2&&q.type!=10)||!q.w||!q.h||q.w>W||q.h>H||q.x>W-q.w||q.y>H-q.h||!decode(q,buf.data()))break;
   if(!ready.exchange(true)){
    PostMessage(win,WM_APP+1,0,0);
    if(preferHevc&&hevcAvailable)emit(9,1,0,"");
    if(!exactMode)emit(6,0,0,"");
    emit(11,selectedProfile,0,"");
   }
  }
 }
 ready=false;
 AcquireSRWLockExclusive(&sendGuard);
 if(sock!=INVALID_SOCKET){closesocket(sock);sock=INVALID_SOCKET;}
 ReleaseSRWLockExclusive(&sendGuard);
 releaseDecoder();
 if(audio)waveOutReset(audio);
 Sleep(1200);
 }
 return 0;
}
D2D1_RECT_F dest(){
 RECT r;GetClientRect(win,&r);
 float s=std::min(float(r.right)/W,float(r.bottom)/H);
 if(actualPixels && s>=1.0f)s=1.0f;
 float x=floorf((r.right-W*s)/2),y=floorf((r.bottom-H*s)/2);
 return D2D1::RectF(x,y,x+W*s,y+H*s);
}
void paint(){
 PAINTSTRUCT ps;BeginPaint(win,&ps);
 RECT r;GetClientRect(win,&r);
 if(paintGpu(dest())){EndPaint(win,&ps);return;}
 if(!target){
  auto props=D2D1::RenderTargetProperties();
  props.dpiX=props.dpiY=96;
  props.type=D2D1_RENDER_TARGET_TYPE_HARDWARE;
  auto windowProps=D2D1::HwndRenderTargetProperties(win,D2D1::SizeU(r.right,r.bottom));
  if(FAILED(factory->CreateHwndRenderTarget(props,windowProps,&target))){
   props.type=D2D1_RENDER_TARGET_TYPE_SOFTWARE;
   factory->CreateHwndRenderTarget(props,windowProps,&target);
  }
 }
 if(bitmap && (bitmap->GetPixelSize().width!=(UINT)W.load() || bitmap->GetPixelSize().height!=(UINT)H.load())){bitmap->Release();bitmap=nullptr;}
 if(target&&!bitmap){
  AcquireSRWLockExclusive(&guard);
  dirty={0,0,W,H};
  ReleaseSRWLockExclusive(&guard);
  target->CreateBitmap(D2D1::SizeU(W,H),D2D1::BitmapProperties(D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM,D2D1_ALPHA_MODE_IGNORE)),&bitmap);
 }
 if(bitmap){
  AcquireSRWLockExclusive(&guard);
  if(!IsRectEmpty(&dirty)){
   D2D1_RECT_U region={UINT(dirty.left),UINT(dirty.top),UINT(dirty.right),UINT(dirty.bottom)};
   if(SUCCEEDED(bitmap->CopyFromMemory(&region,pixels[dirty.top]+dirty.left*4,MAX_W*4)))SetRectEmpty(&dirty);
  }
  ReleaseSRWLockExclusive(&guard);
  target->BeginDraw();target->Clear(D2D1::ColorF(0u));
  auto box=dest();
  auto filter=(std::abs((box.right-box.left)-W.load())<0.01f&&std::abs((box.bottom-box.top)-H.load())<0.01f)?
   D2D1_BITMAP_INTERPOLATION_MODE_NEAREST_NEIGHBOR:D2D1_BITMAP_INTERPOLATION_MODE_LINEAR;
  target->DrawBitmap(bitmap,box,1.0f,filter);
  if(FAILED(target->EndDraw())){bitmap->Release();bitmap=nullptr;target->Release();target=nullptr;}
 }
 EndPaint(win,&ps);
}
void emit(int type,int a=0,int b=0,const char *key=""){
 if(!ready)return;
 AcquireSRWLockExclusive(&sendGuard);
 if(ready&&sock!=INVALID_SOCKET){
  Input e={type,a,b,{}};
  strncpy(e.key,key,31);
  if(send(sock,(char*)&e,sizeof e,0)!=sizeof e)shutdown(sock,SD_BOTH);
 }
 ReleaseSRWLockExclusive(&sendGuard);
}
static void updateSettingsMenu(HWND h){
 (void)h;
 CheckMenuRadioItem(profileMenu,menuProfile,menuProfile+3,menuProfile+selectedProfile,MF_BYCOMMAND);
 CheckMenuRadioItem(wheelMenu,menuScroll,menuScroll+2,menuScroll+wheelSpeed,MF_BYCOMMAND);
}
static void selectProfile(HWND h,int profile){
 selectedProfile=profile;emit(11,profile,0,"");
 char title[120];
 snprintf(title,sizeof title,"RGBDesk | %s profile | F7 profile | F6 scroll",profileNames[profile]);
 SetWindowTextA(h,title);updateSettingsMenu(h);
}
static void selectWheel(HWND h,int speed){
 wheelSpeed=speed;
 char title[120];snprintf(title,sizeof title,"RGBDesk | %s scrolling | F6 scroll | F7 profile",wheelNames[speed]);
 SetWindowTextA(h,title);updateSettingsMenu(h);
}
static int wheelStep(double &remaining){
 if(std::abs(remaining)<1.0)return 0;
 int step=int(std::round(remaining/4.0));
 if(!step)step=remaining<0?-1:1;
 // Finish a detent in a short series while allowing rapid rotations.
 step=std::max(-30,std::min(30,step));
 remaining-=step;
 return step;
}
void keyevent(int k,bool down){
 char name[32]={};
 if(k>='A'&&k<='Z')sprintf(name,"Key%c",k);
 else if(k>='0'&&k<='9')sprintf(name,"Digit%c",k);
 else if(k>=VK_F1&&k<=VK_F12)sprintf(name,"F%d",k-VK_F1+1);
 else{
  struct Mapping{int vk;const char *code;};
  static Mapping keys[]={{VK_RETURN,"Enter"},{VK_SPACE,"Space"},{VK_BACK,"Backspace"},{VK_ESCAPE,"Escape"},
  {VK_TAB,"Tab"},{VK_DELETE,"Delete"},{VK_HOME,"Home"},{VK_END,"End"},{VK_PRIOR,"PageUp"},{VK_NEXT,"PageDown"},
  {VK_LEFT,"ArrowLeft"},{VK_RIGHT,"ArrowRight"},{VK_UP,"ArrowUp"},{VK_DOWN,"ArrowDown"},
  {VK_CONTROL,"ControlLeft"},{VK_MENU,"AltLeft"},{VK_SHIFT,"ShiftLeft"},{VK_LWIN,"MetaLeft"},
  {VK_OEM_1,"Semicolon"},{VK_OEM_2,"Slash"},{VK_OEM_3,"Backquote"},{VK_OEM_4,"BracketLeft"},
  {VK_OEM_5,"Backslash"},{VK_OEM_6,"BracketRight"},{VK_OEM_7,"Quote"},{VK_OEM_PLUS,"Equal"},
  {VK_OEM_MINUS,"Minus"},{VK_OEM_COMMA,"Comma"},{VK_OEM_PERIOD,"Period"}};
  for(auto m:keys)if(k==m.vk)strcpy(name,m.code);
 }
 if(*name)emit(4,down,(GetKeyState(VK_SHIFT)<0)+2*(GetKeyState(VK_CONTROL)<0)+4*(GetKeyState(VK_MENU)<0),name);
}
LRESULT CALLBACK proc(HWND h,UINT m,WPARAM w,LPARAM l){
 static bool paintTimerPending=false;
 switch(m){
 case WM_APP:
  MessageBoxA(h,w==2?"The computer name could not be resolved. Check the address and connect again.":"Connection ended. Check the VPN connection.","RGBDesk",MB_OK);
  DestroyWindow(h);return 0;
 case WM_APP+2:SetWindowTextA(h,"RGBDesk | Reconnecting...");return 0;
 case WM_APP+3:{
  ULONGLONG due=presentAt.load(),now=GetTickCount64();
  if(due<=now){KillTimer(h,1);paintTimerPending=false;InvalidateRect(h,nullptr,FALSE);}
  else if(!paintTimerPending){paintTimerPending=SetTimer(h,1,UINT(due-now),nullptr)!=0;}
  return 0;
 }
 case WM_TIMER:
  if(w==1){KillTimer(h,1);paintTimerPending=false;InvalidateRect(h,nullptr,FALSE);}
  if(w==2){
   int dx=wheelStep(wheelX),dy=wheelStep(wheelY);
   if(dx||dy)emit(12,dx,dy,"");
   if(std::abs(wheelX)<1&&std::abs(wheelY)<1){KillTimer(h,2);SetTimer(h,3,200,nullptr);}
  }
  if(w==3){KillTimer(h,3);emit(13,0,0,"");}
  if(w==4){
   KillTimer(h,4);
   RECT rect;GetClientRect(h,&rect);
   int width=rect.right&~1,height=rect.bottom&~1;
   if(viewportAvailable&&width>=800&&width<=MAX_W&&height>=600&&height<=MAX_H&&(width!=W||height!=H))
    emit(14,width,height,"");
  }
  if(w==5){sessionBarTimer();}
  return 0;
 case WM_SYSCOMMAND:
  if(w>=menuProfile&&w<=menuProfile+3){selectProfile(h,int(w-menuProfile));return 0;}
  if(w>=menuScroll&&w<=menuScroll+2){selectWheel(h,int(w-menuScroll));return 0;}
  break;
 case WM_APP+1:{
  char title[160];
  snprintf(title,sizeof title,"RGBDesk | %dx%d | Lossless RGB | F9 quality | F10 scale | F11 fullscreen",W.load(),H.load());
  SetWindowTextA(h,title);
  return 0;
 }
 case WM_PAINT:if(win)paint();else ValidateRect(h,nullptr);return 0;
 case WM_SIZE:
  if(w==SIZE_MINIMIZED)showSessionBar(false);
  else{
   resizeGpu(LOWORD(l),HIWORD(l));
   if(target)target->Resize(D2D1::SizeU(LOWORD(l),HIWORD(l)));
   if(viewportAvailable&&ready)SetTimer(h,4,300,nullptr);
   if(viewerFull)syncSessionBar();
  }
  InvalidateRect(h,nullptr,FALSE);return 0;
 case WM_MOVE:
  if(viewerFull)placeSessionBar();
  return 0;
 case WM_KILLFOCUS:KillTimer(h,2);KillTimer(h,3);wheelX=wheelY=0;emit(5);return 0;
 case WM_MOUSEMOVE:{
  sessionBarMouse(h,short(HIWORD(l)));
  auto d=dest();if(d.right>d.left)emit(1,std::max(0,std::min(W-1,int((short(LOWORD(l))-d.left)*W/(d.right-d.left)))),std::max(0,std::min(H-1,int((short(HIWORD(l))-d.top)*H/(d.bottom-d.top)))));
  return 0;}
 case WM_LBUTTONDOWN:case WM_MBUTTONDOWN:case WM_RBUTTONDOWN:
  SetCapture(h);emit(2,m==WM_LBUTTONDOWN?0:m==WM_MBUTTONDOWN?1:2,1);return 0;
 case WM_LBUTTONUP:case WM_MBUTTONUP:case WM_RBUTTONUP:
  ReleaseCapture();emit(2,m==WM_LBUTTONUP?0:m==WM_MBUTTONUP?1:2,0);return 0;
 case WM_MOUSEWHEEL:case WM_MOUSEHWHEEL:{
  POINT p={short(LOWORD(l)),short(HIWORD(l))};ScreenToClient(h,&p);
  auto d=dest();
  if(d.right>d.left&&d.bottom>d.top){
   emit(1,std::max(0,std::min(W-1,int((p.x-d.left)*W/(d.right-d.left)))),std::max(0,std::min(H-1,int((p.y-d.top)*H/(d.bottom-d.top)))));
   int delta=GET_WHEEL_DELTA_WPARAM(w);
   if(profileAvailable){
    double pixels=double(delta)*wheelPixels[wheelSpeed]/WHEEL_DELTA;
    if(m==WM_MOUSEHWHEEL)wheelX=std::max(-480.0,std::min(480.0,wheelX+pixels));
    else wheelY=std::max(-480.0,std::min(480.0,wheelY-pixels));
    KillTimer(h,3);SetTimer(h,2,10,nullptr);
   }else emit(3,m==WM_MOUSEHWHEEL?delta:0,m==WM_MOUSEWHEEL?-delta:0);
  }
  return 0;}
 case WM_SYSKEYDOWN:case WM_SYSKEYUP:case WM_KEYDOWN:case WM_KEYUP:
  if(viewerFull&&(GetKeyState(VK_CONTROL)&0x8000)&&(GetKeyState(VK_MENU)&0x8000)&&(w==VK_HOME||w==VK_CANCEL||w==VK_PAUSE)){
   if(m==WM_KEYDOWN||m==WM_SYSKEYDOWN){
    if(w==VK_HOME)revealSessionBar();
    else setViewerFullscreen(h,!viewerFull);
   }
   return 0;
  }
  if(w==VK_F7||w==VK_F6){
   if(m==WM_KEYDOWN&&!(l&(1<<30))){
    if(w==VK_F7)selectProfile(h,(selectedProfile+1)%4);
    else selectWheel(h,(wheelSpeed+1)%3);
   }
   return 0;
  }
  if(w==VK_F8){
   if(m==WM_KEYDOWN&&!(l&(1<<30))){
    if(!hevcAvailable)MessageBoxA(h,"HEVC decoder is not available on this system.","RGBDesk",MB_OK);
    else {preferHevc=!preferHevc;emit(9,preferHevc,0,"");}
   }
   return 0;
  }
  if(w==VK_F9 || w==VK_F10){
   if(m==WM_KEYDOWN&&!(l&(1<<30))){
    if(w==VK_F9){exactMode=!exactMode;emit(6,exactMode);
     SetWindowTextA(h,exactMode?"RGBDesk | Lossless RGB":"RGBDesk | Video quality");}
    else{actualPixels=!actualPixels;InvalidateRect(h,nullptr,FALSE);}
   }
   return 0;
  }
  if(w==VK_F11){
   if(m==WM_KEYDOWN&&!(l&(1<<30)))setViewerFullscreen(h,!viewerFull);
   return 0;
  }
  if(w==VK_F4&&m==WM_SYSKEYDOWN){DestroyWindow(h);return 0;}
  keyevent(w,m==WM_KEYDOWN||m==WM_SYSKEYDOWN);return 0;
 case WM_DESTROY:
  if(sessionBar){DestroyWindow(sessionBar);sessionBar=nullptr;}
  if(barFont){DeleteObject(barFont);barFont=nullptr;}
  quitting=true;ready=false;PostQuitMessage(0);return 0;
 }
 return DefWindowProc(h,m,w,l);
}
int WINAPI WinMain(HINSTANCE instance,HINSTANCE,LPSTR,int){
 using DpiContextFn=BOOL(WINAPI*)(HANDLE);
 auto setDpi=(DpiContextFn)GetProcAddress(GetModuleHandleA("user32.dll"),"SetProcessDpiAwarenessContext");
 if(!setDpi || !setDpi((HANDLE)-4))SetProcessDPIAware();
 WSADATA ws;
 if(WSAStartup(MAKEWORD(2,2),&ws)||FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED,&factory)))return 1;
 session.port=7451;session.actualPixels=true;session.lossless=true;session.socket=INVALID_SOCKET;
 if(!showConnectDialog(instance,&session))return 0;
 actualPixels=session.actualPixels;exactMode=session.lossless;preferHevc=session.hevc;
 selectedProfile=session.profile;wheelSpeed=session.wheel;
 WNDCLASS wc={};wc.lpfnWndProc=proc;wc.hInstance=instance;wc.hCursor=LoadCursor(nullptr,IDC_ARROW);wc.lpszClassName="RGBDesk";
 RegisterClass(&wc);
 char title[320];
 snprintf(title,sizeof title,"RGBDesk | %s:%d | Connecting",session.host,session.port);
 win=CreateWindow(wc.lpszClassName,title,WS_OVERLAPPEDWINDOW,CW_USEDEFAULT,CW_USEDEFAULT,1280,760,nullptr,nullptr,instance,nullptr);
 HMENU system=GetSystemMenu(win,FALSE);
 AppendMenuA(system,MF_SEPARATOR,0,nullptr);
 profileMenu=CreatePopupMenu();wheelMenu=CreatePopupMenu();
 for(UINT i=0;i<4;i++)AppendMenuA(profileMenu,MF_STRING,menuProfile+i,profileNames[i]);
 for(UINT i=0;i<3;i++)AppendMenuA(wheelMenu,MF_STRING,menuScroll+i,wheelNames[i]);
 AppendMenuA(system,MF_POPUP,(UINT_PTR)profileMenu,"Streaming profile (F7)");
 AppendMenuA(system,MF_POPUP,(UINT_PTR)wheelMenu,"Scroll speed (F6)");
 updateSettingsMenu(win);
 if(!initializeGpu()){releaseGpu(backBuffer);releaseGpu(swapChain);releaseGpu(drawing);releaseGpu(renderContext);releaseGpu(renderDevice);}
 ShowWindow(win,SW_SHOWMAXIMIZED);
 GetWindowRect(win,&viewerSaved);
 createSessionBar(instance);
 if(session.fullscreen)setViewerFullscreen(win,true);
 CreateThread(nullptr,0,network,nullptr,0,nullptr);
 MSG msg;while(GetMessage(&msg,nullptr,0,0)>0){TranslateMessage(&msg);DispatchMessage(&msg);}
 return 0;
}
