// Connection window shown before the viewer. Layout follows the Windows
// Remote Desktop client: Computer, Connect, Show Options. The sign-in step
// follows the NICE DCV client: enter the server, then authenticate.
#pragma once

struct ConnectSettings {
 char host[256];
 int port;
 bool gnome;
 char key[33];
 bool remember;
 bool fullscreen;
 bool actualPixels;
 bool lossless;
 int profile;
 int wheel;
 bool hevc;
 SOCKET socket;
};

enum {
 RGB_IDC_COMPUTER=1001, RGB_IDC_CONNECT, RGB_IDC_CANCEL, RGB_IDC_HELP, RGB_IDC_OPTIONS,
 RGB_IDC_TAB, RGB_IDC_PORT, RGB_IDC_DESKTOP, RGB_IDC_KEY, RGB_IDC_REMEMBER, RGB_IDC_SHOWKEY,
 RGB_IDC_FULLSCREEN, RGB_IDC_PIXELS, RGB_IDC_LOSSLESS, RGB_IDC_PROFILE, RGB_IDC_SCROLL, RGB_IDC_HEVC,
 RGB_IDC_LOGIN, RGB_IDC_BACK, RGB_IDC_STATUS, RGB_IDC_NOTE,
 RGB_IDC_PORTLABEL, RGB_IDC_DESKTOPLABEL, RGB_IDC_PROFILELABEL, RGB_IDC_SCROLLLABEL
};
enum { WM_CONNECT_DONE=WM_APP+40 };

struct ConnectUi {
 HWND window;
 HINSTANCE instance;
 HFONT font, titleFont;
 ConnectSettings *settings;
 bool expanded, loginPage, busy, accepted;
 char recent[8][256];
 int recentCount;
 SOCKET pending;
 HANDLE worker;
};

static ConnectUi ui;
static int uiDpi=96;

static int S(int value){return MulDiv(value,uiDpi,96);}

static void uiFont(HWND control){
 if(control&&ui.font)SendMessage(control,WM_SETFONT,(WPARAM)ui.font,TRUE);
}

static HWND uiChild(const char *cls,const char *text,DWORD style,int id){
 HWND control=CreateWindowExA(0,cls,text,WS_CHILD|style,0,0,10,10,ui.window,(HMENU)(INT_PTR)id,ui.instance,nullptr);
 uiFont(control);
 return control;
}

static void uiText(int id,char *out,int cap){
 GetDlgItemTextA(ui.window,id,out,cap);
}

static void uiStatus(const char *text){
 SetDlgItemTextA(ui.window,RGB_IDC_STATUS,text?text:"");
}

static void settingsPath(char *out,int cap,const char *name){
 char root[MAX_PATH]={};
 DWORD n=GetEnvironmentVariableA("LOCALAPPDATA",root,MAX_PATH);
 if(!n||n>=MAX_PATH)GetTempPathA(MAX_PATH,root);
 snprintf(out,cap,"%s\\RGBDesk",root);
 CreateDirectoryA(out,nullptr);
 size_t used=strlen(out);
 snprintf(out+used,cap-int(used),"\\%s",name);
}

static void exeSidePath(char *out,int cap,const char *name){
 GetModuleFileNameA(nullptr,out,cap);
 char *slash=strrchr(out,'\\');
 if(!slash||slash-out>cap-32){out[0]=0;return;}
 strcpy(slash+1,name);
}

static bool readKeyFile(const char *path,char *key){
 FILE *file=fopen(path,"rb");
 if(!file)return false;
 size_t got=fread(key,1,32,file);
 fclose(file);
 if(got!=32)return false;
 key[32]=0;
 return true;
}

static void trimCopy(char *dst,int cap,const char *src){
 while(*src==' '||*src=='\t')src++;
 snprintf(dst,cap,"%s",src);
 size_t n=strlen(dst);
 while(n&&(dst[n-1]==' '||dst[n-1]=='\t'||dst[n-1]=='\r'||dst[n-1]=='\n'))dst[--n]=0;
}

static bool parseEndpoint(const char *text,char *host,int hostCap,int *port){
 char value[256];
 trimCopy(value,sizeof value,text);
 if(!value[0])return false;
 char *colon=strrchr(value,':');
 if(colon&&colon!=value&&strchr(value,':')==colon){
  *colon=0;
  int parsed=atoi(colon+1);
  if(parsed<1||parsed>65535)return false;
  *port=parsed;
 }
 if(!value[0]||strlen(value)>=size_t(hostCap))return false;
 strcpy(host,value);
 return true;
}

static bool resolveHost(const char *host,in_addr *address){
 if(inet_pton(AF_INET,host,address)==1)return true;
 addrinfo hints={},*result=nullptr;
 hints.ai_family=AF_INET;
 hints.ai_socktype=SOCK_STREAM;
 if(getaddrinfo(host,nullptr,&hints,&result)||!result)return false;
 *address=((sockaddr_in*)result->ai_addr)->sin_addr;
 freeaddrinfo(result);
 return true;
}

static void rememberRecent(const char *host){
 char next[8][256]={};
 int count=0;
 snprintf(next[count++],256,"%s",host);
 for(int i=0;i<ui.recentCount&&count<8;i++){
  if(!_stricmp(ui.recent[i],host))continue;
  snprintf(next[count++],256,"%s",ui.recent[i]);
 }
 ui.recentCount=count;
 for(int i=0;i<count;i++)snprintf(ui.recent[i],256,"%s",next[i]);
}

static const char *desktopSection(bool gnome){return gnome?"gnome":"sway";}

static void loadSavedSettings(ConnectSettings *settings){
 char ini[MAX_PATH],keyPath[MAX_PATH],side[MAX_PATH],buffer[512],exe[MAX_PATH];
 GetModuleFileNameA(nullptr,exe,sizeof exe);
 const char *exeName=strrchr(exe,'\\');
 exeName=exeName?exeName+1:exe;
 settings->gnome=strstr(exeName,"GNOME")!=nullptr||strstr(GetCommandLineA(),"--gnome")!=nullptr;
 settings->port=settings->gnome?7452:7451;
 settingsPath(ini,sizeof ini,"connection.ini");
 GetPrivateProfileStringA("connection","host","",settings->host,sizeof settings->host,ini);
 settings->port=GetPrivateProfileIntA(desktopSection(settings->gnome),"port",settings->gnome?7452:7451,ini);
 if(settings->port<1||settings->port>65535)settings->port=settings->gnome?7452:7451;
 settings->remember=GetPrivateProfileIntA("connection","remember",0,ini)!=0;
 settings->fullscreen=GetPrivateProfileIntA("display","fullscreen",0,ini)!=0;
 settings->actualPixels=GetPrivateProfileIntA("display","actual",1,ini)!=0;
 settings->lossless=GetPrivateProfileIntA("display","lossless",1,ini)!=0;
 settings->profile=GetPrivateProfileIntA("experience","profile",0,ini);
 settings->wheel=GetPrivateProfileIntA("experience","scroll",0,ini);
 settings->hevc=GetPrivateProfileIntA("experience","hevc",0,ini)!=0;
 if(settings->profile<0||settings->profile>3)settings->profile=0;
 if(settings->wheel<0||settings->wheel>2)settings->wheel=0;
 if(settings->port<1||settings->port>65535)settings->port=settings->gnome?7452:7451;
 GetPrivateProfileStringA("connection","recent","",buffer,sizeof buffer,ini);
 ui.recentCount=0;
 for(char *part=strtok(buffer,"|");part&&ui.recentCount<8;part=strtok(nullptr,"|")){
  trimCopy(ui.recent[ui.recentCount],256,part);
  if(ui.recent[ui.recentCount][0])ui.recentCount++;
 }
 if(!settings->host[0]){
  exeSidePath(side,sizeof side,"server.txt");
  FILE *file=side[0]?fopen(side,"rb"):nullptr;
  if(file){
   if(fgets(buffer,sizeof buffer,file))trimCopy(settings->host,sizeof settings->host,buffer);
   fclose(file);
  }
 }
 settings->key[0]=0;
 if(settings->remember){
  settingsPath(keyPath,sizeof keyPath,"access.key");
  readKeyFile(keyPath,settings->key);
 }
 if(!settings->key[0]){
  exeSidePath(side,sizeof side,"access.key");
  if(side[0])readKeyFile(side,settings->key);
 }
}

static void saveSettings(const ConnectSettings *settings){
 char ini[MAX_PATH],keyPath[MAX_PATH],recent[2048]="",number[32];
 settingsPath(ini,sizeof ini,"connection.ini");
 WritePrivateProfileStringA("connection","host",settings->host,ini);
 snprintf(number,sizeof number,"%d",settings->port);
 WritePrivateProfileStringA(desktopSection(settings->gnome),"port",number,ini);
 WritePrivateProfileStringA("connection","remember",settings->remember?"1":"0",ini);
 for(int i=0;i<ui.recentCount;i++){
  if(i)strcat(recent,"|");
  strcat(recent,ui.recent[i]);
 }
 WritePrivateProfileStringA("connection","recent",recent,ini);
 WritePrivateProfileStringA("display","fullscreen",settings->fullscreen?"1":"0",ini);
 WritePrivateProfileStringA("display","actual",settings->actualPixels?"1":"0",ini);
 WritePrivateProfileStringA("display","lossless",settings->lossless?"1":"0",ini);
 snprintf(number,sizeof number,"%d",settings->profile);
 WritePrivateProfileStringA("experience","profile",number,ini);
 snprintf(number,sizeof number,"%d",settings->wheel);
 WritePrivateProfileStringA("experience","scroll",number,ini);
 WritePrivateProfileStringA("experience","hevc",settings->hevc?"1":"0",ini);
 settingsPath(keyPath,sizeof keyPath,"access.key");
 if(settings->remember){
  FILE *file=fopen(keyPath,"wb");
  if(file){fwrite(settings->key,1,32,file);fclose(file);}
 }else DeleteFileA(keyPath);
}

static void applyCommandLine(ConnectSettings *settings){
 const char *command=GetCommandLineA();
 const char *portOption=strstr(command,"--port=");
 if(portOption){
  int value=atoi(portOption+7);
  if(value>=1&&value<=65535)settings->port=value;
 }
 const char *cursor=command;
 if(*cursor=='"'){cursor++;while(*cursor&&*cursor!='"')cursor++;if(*cursor)cursor++;}
 else while(*cursor&&*cursor!=' ')cursor++;
 while(*cursor==' ')cursor++;
 while(*cursor){
  char token[256];
  int n=0;
  if(*cursor=='"'){cursor++;while(*cursor&&*cursor!='"'&&n<255)token[n++]=*cursor++;if(*cursor=='"')cursor++;}
  else while(*cursor&&*cursor!=' '&&n<255)token[n++]=*cursor++;
  token[n]=0;
  while(*cursor==' ')cursor++;
  if(!token[0]||token[0]=='-'||token[0]=='/')continue;
  char host[256];
  int port=settings->port;
  if(parseEndpoint(token,host,sizeof host,&port)){
   snprintf(settings->host,sizeof settings->host,"%s",host);
   settings->port=port;
  }
  break;
 }
}

static void fillComputerList(){
 HWND computer=GetDlgItem(ui.window,RGB_IDC_COMPUTER);
 SendMessageA(computer,CB_RESETCONTENT,0,0);
 for(int i=0;i<ui.recentCount;i++)SendMessageA(computer,CB_ADDSTRING,0,(LPARAM)ui.recent[i]);
}

static void showControl(int id,bool show){
 ShowWindow(GetDlgItem(ui.window,id),show?SW_SHOW:SW_HIDE);
}

static void place(int id,int x,int y,int w,int h){
 SetWindowPos(GetDlgItem(ui.window,id),nullptr,S(x),S(y),S(w),S(h),SWP_NOZORDER);
}

static void layoutConnectWindow(){
 RECT client;GetClientRect(ui.window,&client);
 bool options=ui.expanded&&!ui.loginPage;
 int width=480;
 int height=ui.loginPage?268:(options?486:236);
 RECT want={0,0,S(width),S(height)};
 AdjustWindowRectEx(&want,GetWindowLong(ui.window,GWL_STYLE),FALSE,GetWindowLong(ui.window,GWL_EXSTYLE));
 RECT current;GetWindowRect(ui.window,&current);
 SetWindowPos(ui.window,nullptr,current.left,current.top,want.right-want.left,want.bottom-want.top,SWP_NOZORDER|SWP_NOACTIVATE);

 int idsConnect[]={RGB_IDC_COMPUTER,RGB_IDC_CONNECT,RGB_IDC_OPTIONS,RGB_IDC_HELP};
 int idsLogin[]={RGB_IDC_KEY,RGB_IDC_REMEMBER,RGB_IDC_SHOWKEY,RGB_IDC_LOGIN,RGB_IDC_BACK};
 int idsOptions[]={RGB_IDC_TAB,RGB_IDC_PORT,RGB_IDC_DESKTOP,RGB_IDC_FULLSCREEN,RGB_IDC_PIXELS,RGB_IDC_LOSSLESS,RGB_IDC_PROFILE,RGB_IDC_SCROLL,RGB_IDC_HEVC,RGB_IDC_NOTE,RGB_IDC_PORTLABEL,RGB_IDC_DESKTOPLABEL,RGB_IDC_PROFILELABEL,RGB_IDC_SCROLLLABEL};
 for(int id:idsConnect)showControl(id,!ui.loginPage);
 for(int id:idsLogin)showControl(id,ui.loginPage);
 for(int id:idsOptions)showControl(id,options);
 showControl(RGB_IDC_CANCEL,true);
 showControl(RGB_IDC_STATUS,true);

 if(!ui.loginPage){
  place(RGB_IDC_COMPUTER,118,96,340,160);
  place(RGB_IDC_STATUS,16,126,448,18);
  int buttonY=options?442:190;
  place(RGB_IDC_OPTIONS,318,buttonY,146,28);
  place(RGB_IDC_CONNECT,16,buttonY,100,28);
  place(RGB_IDC_CANCEL,124,buttonY,88,28);
  place(RGB_IDC_HELP,220,buttonY,80,28);
  if(options){
   place(RGB_IDC_TAB,16,156,448,274);
   int tab=SendDlgItemMessageA(ui.window,RGB_IDC_TAB,TCM_GETCURSEL,0,0);
   bool general=tab==0,display=tab==1,experience=tab==2,advanced=tab==3;
   showControl(RGB_IDC_PORT,general);showControl(RGB_IDC_DESKTOP,general);
   showControl(RGB_IDC_PORTLABEL,general);showControl(RGB_IDC_DESKTOPLABEL,general);
   showControl(RGB_IDC_FULLSCREEN,display);showControl(RGB_IDC_PIXELS,display);showControl(RGB_IDC_LOSSLESS,display);
   showControl(RGB_IDC_PROFILE,experience);showControl(RGB_IDC_SCROLL,experience);showControl(RGB_IDC_HEVC,experience);
   showControl(RGB_IDC_PROFILELABEL,experience);showControl(RGB_IDC_SCROLLLABEL,experience);
   showControl(RGB_IDC_NOTE,advanced);
   place(RGB_IDC_PORTLABEL,40,202,100,22);
   place(RGB_IDC_DESKTOPLABEL,40,236,100,22);
   place(RGB_IDC_PROFILELABEL,40,202,100,22);
   place(RGB_IDC_SCROLLLABEL,40,242,100,22);
   place(RGB_IDC_PORT,150,202,100,24);
   place(RGB_IDC_DESKTOP,150,236,220,120);
   place(RGB_IDC_FULLSCREEN,40,202,360,22);
   place(RGB_IDC_PIXELS,40,230,360,22);
   place(RGB_IDC_LOSSLESS,40,258,400,22);
   place(RGB_IDC_PROFILE,150,202,180,140);
   place(RGB_IDC_SCROLL,150,242,180,120);
   place(RGB_IDC_HEVC,40,288,400,22);
   place(RGB_IDC_NOTE,40,202,400,150);
   int raised[]={RGB_IDC_PORT,RGB_IDC_DESKTOP,RGB_IDC_PORTLABEL,RGB_IDC_DESKTOPLABEL,RGB_IDC_FULLSCREEN,RGB_IDC_PIXELS,RGB_IDC_LOSSLESS,RGB_IDC_PROFILE,RGB_IDC_SCROLL,RGB_IDC_HEVC,RGB_IDC_PROFILELABEL,RGB_IDC_SCROLLLABEL,RGB_IDC_NOTE};
   for(int id:raised)SetWindowPos(GetDlgItem(ui.window,id),HWND_TOP,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE);
  }
 }else{
  place(RGB_IDC_KEY,118,112,250,24);
  place(RGB_IDC_SHOWKEY,376,112,84,24);
  place(RGB_IDC_REMEMBER,118,146,280,22);
  place(RGB_IDC_STATUS,16,176,448,32);
  place(RGB_IDC_LOGIN,16,220,100,28);
  place(RGB_IDC_BACK,124,220,88,28);
  place(RGB_IDC_CANCEL,220,220,88,28);
 }
 InvalidateRect(ui.window,nullptr,TRUE);
}

static void setBusy(bool busy){
 ui.busy=busy;
 EnableWindow(GetDlgItem(ui.window,RGB_IDC_CONNECT),!busy);
 EnableWindow(GetDlgItem(ui.window,RGB_IDC_LOGIN),!busy);
 EnableWindow(GetDlgItem(ui.window,RGB_IDC_COMPUTER),!busy);
 EnableWindow(GetDlgItem(ui.window,RGB_IDC_KEY),!busy);
 EnableWindow(GetDlgItem(ui.window,RGB_IDC_OPTIONS),!busy);
 EnableWindow(GetDlgItem(ui.window,RGB_IDC_BACK),!busy);
}

static bool collectConnection(char *error,int errorCap){
 char typed[256],host[256];
 uiText(RGB_IDC_COMPUTER,typed,sizeof typed);
 int port=ui.settings->port;
 if(ui.expanded){
  char portText[16];
  uiText(RGB_IDC_PORT,portText,sizeof portText);
  if(portText[0]){
   port=atoi(portText);
   if(port<1||port>65535){snprintf(error,errorCap,"Enter a port from 1 to 65535.");return false;}
  }
  int desktop=int(SendDlgItemMessageA(ui.window,RGB_IDC_DESKTOP,CB_GETCURSEL,0,0));
  ui.settings->gnome=desktop==0;
 }
 if(!parseEndpoint(typed,host,sizeof host,&port)){
  snprintf(error,errorCap,"Enter the instance IP address or host name.");
  return false;
 }
 in_addr address{};
 if(!resolveHost(host,&address)){
  snprintf(error,errorCap,"That computer name could not be found. Check the IP address.");
  return false;
 }
 snprintf(ui.settings->host,sizeof ui.settings->host,"%s",host);
 ui.settings->port=port;
 return true;
}

static void collectOptions(){
 if(!ui.expanded)return;
 ui.settings->fullscreen=SendDlgItemMessageA(ui.window,RGB_IDC_FULLSCREEN,BM_GETCHECK,0,0)==BST_CHECKED;
 ui.settings->actualPixels=SendDlgItemMessageA(ui.window,RGB_IDC_PIXELS,BM_GETCHECK,0,0)==BST_CHECKED;
 ui.settings->lossless=SendDlgItemMessageA(ui.window,RGB_IDC_LOSSLESS,BM_GETCHECK,0,0)==BST_CHECKED;
 ui.settings->hevc=SendDlgItemMessageA(ui.window,RGB_IDC_HEVC,BM_GETCHECK,0,0)==BST_CHECKED;
 int profile=int(SendDlgItemMessageA(ui.window,RGB_IDC_PROFILE,CB_GETCURSEL,0,0));
 int wheel=int(SendDlgItemMessageA(ui.window,RGB_IDC_SCROLL,CB_GETCURSEL,0,0));
 if(profile>=0&&profile<=3)ui.settings->profile=profile;
 if(wheel>=0&&wheel<=2)ui.settings->wheel=wheel;
 char portText[16];
 uiText(RGB_IDC_PORT,portText,sizeof portText);
 int port=atoi(portText);
 if(port>=1&&port<=65535)ui.settings->port=port;
 int desktop=int(SendDlgItemMessageA(ui.window,RGB_IDC_DESKTOP,CB_GETCURSEL,0,0));
 if(desktop==0||desktop==1)ui.settings->gnome=desktop==0;
}

struct LoginJob {
 char host[256];
 int port;
 char key[33];
 HWND window;
};

static DWORD WINAPI loginWorker(void *parameter){
 LoginJob *job=(LoginJob*)parameter;
 char *error=(char*)HeapAlloc(GetProcessHeap(),HEAP_ZERO_MEMORY,240);
 SOCKET connected=INVALID_SOCKET;
 in_addr address{};
 if(!resolveHost(job->host,&address)){
  snprintf(error,240,"That computer name could not be found. Check the IP address.");
 }else{
  connected=socket(AF_INET,SOCK_STREAM,0);
  if(connected==INVALID_SOCKET)snprintf(error,240,"The connection could not be started.");
  else{
   u_long nonblock=1;ioctlsocket(connected,FIONBIO,&nonblock);
   sockaddr_in addr={};addr.sin_family=AF_INET;addr.sin_port=htons(u_short(job->port));addr.sin_addr=address;
   int started=connect(connected,(sockaddr*)&addr,sizeof addr);
   if(started!=0&&WSAGetLastError()!=WSAEWOULDBLOCK){
    snprintf(error,240,"Could not reach %s:%d. Check the IP address and the VPN.",job->host,job->port);
    closesocket(connected);connected=INVALID_SOCKET;
   }else{
    fd_set writes,errors;FD_ZERO(&writes);FD_ZERO(&errors);FD_SET(connected,&writes);FD_SET(connected,&errors);
    timeval wait={5,0};
    int readyCount=select(0,nullptr,&writes,&errors,&wait);
    int socketError=0;int socketErrorSize=sizeof socketError;
    getsockopt(connected,SOL_SOCKET,SO_ERROR,(char*)&socketError,&socketErrorSize);
    if(readyCount<=0||socketError||FD_ISSET(connected,&errors)){
     snprintf(error,240,"Could not reach %s:%d. Check the IP address and the VPN.",job->host,job->port);
     closesocket(connected);connected=INVALID_SOCKET;
    }
   }
  }
  if(connected!=INVALID_SOCKET){
   u_long blocking=0;ioctlsocket(connected,FIONBIO,&blocking);
   DWORD sendTimeout=4000;setsockopt(connected,SOL_SOCKET,SO_SNDTIMEO,(char*)&sendTimeout,sizeof sendTimeout);
   if(send(connected,job->key,32,0)!=32){
    snprintf(error,240,"The access key could not be sent.");
    closesocket(connected);connected=INVALID_SOCKET;
   }else{
    fd_set reads;FD_ZERO(&reads);FD_SET(connected,&reads);
    timeval wait={2,0};
    int readyCount=select(0,&reads,nullptr,nullptr,&wait);
    if(readyCount>0){
     char peek=0;
     int got=recv(connected,&peek,1,MSG_PEEK);
     if(got<=0){
      snprintf(error,240,"The access key was rejected, or the desktop closed the connection.");
      closesocket(connected);connected=INVALID_SOCKET;
     }
    }
   }
  }
 }
  if(connected!=INVALID_SOCKET){
  PostMessage(job->window,WM_CONNECT_DONE,1,(LPARAM)connected);
 }else{
  PostMessage(job->window,WM_CONNECT_DONE,0,(LPARAM)error);
  error=nullptr;
 }
 if(error)HeapFree(GetProcessHeap(),0,error);
 SecureZeroMemory(job->key,sizeof job->key);
 HeapFree(GetProcessHeap(),0,job);
 return 0;
}

static void beginLogin(){
 char key[64];
 uiText(RGB_IDC_KEY,key,sizeof key);
 if(strlen(key)!=32){
  uiStatus("Enter the 32-character access key.");
  SetFocus(GetDlgItem(ui.window,RGB_IDC_KEY));
  return;
 }
 collectOptions();
 ui.settings->remember=SendDlgItemMessageA(ui.window,RGB_IDC_REMEMBER,BM_GETCHECK,0,0)==BST_CHECKED;
 memcpy(ui.settings->key,key,32);
 ui.settings->key[32]=0;
 LoginJob *job=(LoginJob*)HeapAlloc(GetProcessHeap(),HEAP_ZERO_MEMORY,sizeof(LoginJob));
 snprintf(job->host,sizeof job->host,"%s",ui.settings->host);
 job->port=ui.settings->port;
 memcpy(job->key,ui.settings->key,33);
 job->window=ui.window;
 setBusy(true);
 char status[160];
 snprintf(status,sizeof status,"Connecting to %s:%d...",ui.settings->host,ui.settings->port);
 uiStatus(status);
 ui.worker=CreateThread(nullptr,0,loginWorker,job,0,nullptr);
 if(!ui.worker){
  setBusy(false);
  uiStatus("The connection could not be started.");
  HeapFree(GetProcessHeap(),0,job);
 }
}

static void paintConnectWindow(HWND window){
 PAINTSTRUCT paint;HDC dc=BeginPaint(window,&paint);
 RECT client;GetClientRect(window,&client);
 HBRUSH face=CreateSolidBrush(RGB(240,240,240));
 FillRect(dc,&client,face);DeleteObject(face);
 RECT header={0,0,client.right,S(64)};
 HBRUSH banner=CreateSolidBrush(RGB(0,90,158));
 FillRect(dc,&header,banner);DeleteObject(banner);
 // Monitor mark, drawn rather than copied from another client.
 HPEN pen=CreatePen(PS_SOLID,S(2),RGB(255,255,255));
 HGDIOBJ oldPen=SelectObject(dc,pen);
 HGDIOBJ oldBrush=SelectObject(dc,GetStockObject(NULL_BRUSH));
 Rectangle(dc,S(16),S(16),S(46),S(40));
 MoveToEx(dc,S(31),S(40),nullptr);LineTo(dc,S(31),S(46));
 MoveToEx(dc,S(22),S(46),nullptr);LineTo(dc,S(40),S(46));
 SelectObject(dc,oldBrush);SelectObject(dc,oldPen);DeleteObject(pen);
 SetBkMode(dc,TRANSPARENT);
 SetTextColor(dc,RGB(255,255,255));
 SelectObject(dc,ui.titleFont);
 RECT title={S(56),S(10),client.right-S(12),S(34)};
 DrawTextA(dc,"RGBDesk",-1,&title,DT_LEFT|DT_SINGLELINE|DT_VCENTER);
 SelectObject(dc,ui.font);
 RECT subtitle={S(56),S(34),client.right-S(12),S(54)};
 DrawTextA(dc,ui.loginPage?"Sign in to the remote desktop":"Remote Desktop Connection",-1,&subtitle,DT_LEFT|DT_SINGLELINE);
 SetTextColor(dc,RGB(32,32,32));
 if(!ui.loginPage){
  RECT hint={S(16),S(72),S(460),S(90)};
  SetTextColor(dc,RGB(70,70,70));
  DrawTextA(dc,"Enter the instance IP address or host name.",-1,&hint,DT_LEFT|DT_SINGLELINE);
  SetTextColor(dc,RGB(32,32,32));
  RECT label={S(16),S(96),S(112),S(118)};
  DrawTextA(dc,"Computer:",-1,&label,DT_LEFT|DT_SINGLELINE|DT_VCENTER);
 }else{
  char line[300];
  snprintf(line,sizeof line,"Computer:  %s:%d",ui.settings->host,ui.settings->port);
  RECT computer={S(16),S(76),S(460),S(98)};
  DrawTextA(dc,line,-1,&computer,DT_LEFT|DT_SINGLELINE);
  RECT label={S(16),S(112),S(112),S(134)};
  DrawTextA(dc,"Access key:",-1,&label,DT_LEFT|DT_SINGLELINE|DT_VCENTER);
 }
 EndPaint(window,&paint);
}

static void showHelp(HWND window){
 MessageBoxA(window,
  "Type the instance IP address, then choose Connect.\n\n"
  "GNOME uses port 7452. Sway uses port 7451.\n"
  "You can also type the address and port together, for example 100.64.0.1:7452.\n\n"
  "After Connect, enter the 32-character access key for that desktop.\n"
  "Show Options sets the desktop, display, and streaming choices.",
  "RGBDesk",MB_OK|MB_ICONINFORMATION);
}

static LRESULT CALLBACK connectProc(HWND window,UINT message,WPARAM wParam,LPARAM lParam){
 switch(message){
 case WM_CREATE:{
  ui.window=window;
  uiChild("COMBOBOX","",WS_TABSTOP|WS_VSCROLL|CBS_DROPDOWN|CBS_AUTOHSCROLL,RGB_IDC_COMPUTER);
  uiChild("BUTTON","Connect",WS_TABSTOP|BS_DEFPUSHBUTTON,RGB_IDC_CONNECT);
  uiChild("BUTTON","Cancel",WS_TABSTOP,RGB_IDC_CANCEL);
  uiChild("BUTTON","Help",WS_TABSTOP,RGB_IDC_HELP);
  uiChild("BUTTON","Show Options >>",WS_TABSTOP,RGB_IDC_OPTIONS);
  uiChild("STATIC","",SS_LEFT,RGB_IDC_STATUS);
  HWND tab=uiChild(WC_TABCONTROLA,"",WS_TABSTOP|TCS_TABS,RGB_IDC_TAB);
  TCITEMA item={};item.mask=TCIF_TEXT;
  const char *tabs[]={"General","Display","Experience","Advanced"};
  for(int i=0;i<4;i++){item.pszText=(char*)tabs[i];SendMessageA(tab,TCM_INSERTITEMA,i,(LPARAM)&item);}
  uiChild("STATIC","Port:",SS_LEFT,RGB_IDC_PORTLABEL);
  uiChild("STATIC","Desktop:",SS_LEFT,RGB_IDC_DESKTOPLABEL);
  uiChild("STATIC","Profile:",SS_LEFT,RGB_IDC_PROFILELABEL);
  uiChild("STATIC","Scrolling:",SS_LEFT,RGB_IDC_SCROLLLABEL);
  uiChild("EDIT","",WS_TABSTOP|WS_BORDER|ES_NUMBER,RGB_IDC_PORT);
  HWND desktop=uiChild("COMBOBOX","",WS_TABSTOP|CBS_DROPDOWNLIST|WS_VSCROLL,RGB_IDC_DESKTOP);
  SendMessageA(desktop,CB_ADDSTRING,0,(LPARAM)"GNOME (port 7452)");
  SendMessageA(desktop,CB_ADDSTRING,0,(LPARAM)"Sway (port 7451)");
  uiChild("BUTTON","Start the session in fullscreen",WS_TABSTOP|BS_AUTOCHECKBOX,RGB_IDC_FULLSCREEN);
  uiChild("BUTTON","Show the desktop at actual pixels",WS_TABSTOP|BS_AUTOCHECKBOX,RGB_IDC_PIXELS);
  uiChild("BUTTON","Use lossless RGB for a still desktop",WS_TABSTOP|BS_AUTOCHECKBOX,RGB_IDC_LOSSLESS);
  HWND profile=uiChild("COMBOBOX","",WS_TABSTOP|CBS_DROPDOWNLIST,RGB_IDC_PROFILE);
  SendMessageA(profile,CB_ADDSTRING,0,(LPARAM)"Auto");
  SendMessageA(profile,CB_ADDSTRING,0,(LPARAM)"Extreme");
  SendMessageA(profile,CB_ADDSTRING,0,(LPARAM)"Balanced");
  SendMessageA(profile,CB_ADDSTRING,0,(LPARAM)"Efficient");
  HWND scroll=uiChild("COMBOBOX","",WS_TABSTOP|CBS_DROPDOWNLIST,RGB_IDC_SCROLL);
  SendMessageA(scroll,CB_ADDSTRING,0,(LPARAM)"Slow");
  SendMessageA(scroll,CB_ADDSTRING,0,(LPARAM)"Normal");
  SendMessageA(scroll,CB_ADDSTRING,0,(LPARAM)"Fast");
  uiChild("BUTTON","Prefer HEVC when this PC can decode it",WS_TABSTOP|BS_AUTOCHECKBOX,RGB_IDC_HEVC);
  uiChild("STATIC","The viewer uses the private VPN address of the instance.\r\n\r\nKeep the access key private. It is the 32-character key created with the desktop, not the Windows or SSH password.",WS_TABSTOP,RGB_IDC_NOTE);
  uiChild("EDIT","",WS_TABSTOP|WS_BORDER|ES_PASSWORD|ES_AUTOHSCROLL,RGB_IDC_KEY);
  SendDlgItemMessageA(window,RGB_IDC_KEY,EM_SETLIMITTEXT,32,0);
  uiChild("BUTTON","Remember this access key on this PC",WS_TABSTOP|BS_AUTOCHECKBOX,RGB_IDC_REMEMBER);
  uiChild("BUTTON","Show",WS_TABSTOP,RGB_IDC_SHOWKEY);
  uiChild("BUTTON","Login",WS_TABSTOP|BS_DEFPUSHBUTTON,RGB_IDC_LOGIN);
  uiChild("BUTTON","Back",WS_TABSTOP,RGB_IDC_BACK);
  fillComputerList();
  SetDlgItemTextA(window,RGB_IDC_COMPUTER,ui.settings->host);
  char portText[16];snprintf(portText,sizeof portText,"%d",ui.settings->port);
  SetDlgItemTextA(window,RGB_IDC_PORT,portText);
  SendDlgItemMessageA(window,RGB_IDC_DESKTOP,CB_SETCURSEL,ui.settings->gnome?0:1,0);
  SendDlgItemMessageA(window,RGB_IDC_FULLSCREEN,BM_SETCHECK,ui.settings->fullscreen?BST_CHECKED:BST_UNCHECKED,0);
  SendDlgItemMessageA(window,RGB_IDC_PIXELS,BM_SETCHECK,ui.settings->actualPixels?BST_CHECKED:BST_UNCHECKED,0);
  SendDlgItemMessageA(window,RGB_IDC_LOSSLESS,BM_SETCHECK,ui.settings->lossless?BST_CHECKED:BST_UNCHECKED,0);
  SendDlgItemMessageA(window,RGB_IDC_HEVC,BM_SETCHECK,ui.settings->hevc?BST_CHECKED:BST_UNCHECKED,0);
  SendDlgItemMessageA(window,RGB_IDC_PROFILE,CB_SETCURSEL,ui.settings->profile,0);
  SendDlgItemMessageA(window,RGB_IDC_SCROLL,CB_SETCURSEL,ui.settings->wheel,0);
  SendDlgItemMessageA(window,RGB_IDC_REMEMBER,BM_SETCHECK,ui.settings->remember?BST_CHECKED:BST_UNCHECKED,0);
  if(ui.settings->key[0])SetDlgItemTextA(window,RGB_IDC_KEY,ui.settings->key);
  layoutConnectWindow();
  SetFocus(GetDlgItem(window,RGB_IDC_COMPUTER));
  SendDlgItemMessageA(window,RGB_IDC_COMPUTER,CB_SETEDITSEL,0,MAKELPARAM(0,-1));
  return 0;
 }
 case WM_PAINT:paintConnectWindow(window);return 0;
 case WM_CTLCOLORSTATIC:
 case WM_CTLCOLORBTN:{
  HDC dc=(HDC)wParam;
  int id=GetDlgCtrlID((HWND)lParam);
  bool option=id==RGB_IDC_PORTLABEL||id==RGB_IDC_DESKTOPLABEL||id==RGB_IDC_PROFILELABEL||id==RGB_IDC_SCROLLLABEL||id==RGB_IDC_NOTE||id==RGB_IDC_FULLSCREEN||id==RGB_IDC_PIXELS||id==RGB_IDC_LOSSLESS||id==RGB_IDC_HEVC;
  SetBkMode(dc,TRANSPARENT);
  SetTextColor(dc,id==RGB_IDC_STATUS?RGB(160,32,32):RGB(32,32,32));
  if(option){
   static HBRUSH white=CreateSolidBrush(RGB(255,255,255));
   SetBkColor(dc,RGB(255,255,255));
   return (LRESULT)white;
  }
  return (LRESULT)GetStockObject(NULL_BRUSH);
 }
 case WM_NOTIFY:
  if(((NMHDR*)lParam)->idFrom==RGB_IDC_TAB&&((NMHDR*)lParam)->code==TCN_SELCHANGE)layoutConnectWindow();
  return 0;
 case WM_COMMAND:{
  int id=LOWORD(wParam),code=HIWORD(wParam);
  if(id==RGB_IDC_DESKTOP&&code==CBN_SELCHANGE){
   int desktop=int(SendDlgItemMessageA(window,RGB_IDC_DESKTOP,CB_GETCURSEL,0,0));
   char portText[16];uiText(RGB_IDC_PORT,portText,sizeof portText);
   int port=atoi(portText);
   if(port==7451||port==7452||!portText[0]){
    snprintf(portText,sizeof portText,"%d",desktop==0?7452:7451);
    SetDlgItemTextA(window,RGB_IDC_PORT,portText);
   }
   return 0;
  }
  if(id==RGB_IDC_SHOWKEY){
   bool hidden=SendDlgItemMessageA(window,RGB_IDC_KEY,EM_GETPASSWORDCHAR,0,0)!=0;
   SendDlgItemMessageA(window,RGB_IDC_KEY,EM_SETPASSWORDCHAR,hidden?0:'*',0);
   SetDlgItemTextA(window,RGB_IDC_SHOWKEY,hidden?"Hide":"Show");
   InvalidateRect(GetDlgItem(window,RGB_IDC_KEY),nullptr,TRUE);
   return 0;
  }
  if(id==RGB_IDC_OPTIONS){
   collectOptions();
   ui.expanded=!ui.expanded;
   SetDlgItemTextA(window,RGB_IDC_OPTIONS,ui.expanded?"Hide Options <<":"Show Options >>");
   layoutConnectWindow();
   return 0;
  }
  if(id==RGB_IDC_HELP){showHelp(window);return 0;}
  if(id==RGB_IDC_CANCEL||id==IDCANCEL){
   if(ui.busy&&ui.pending==INVALID_SOCKET)uiStatus("Cancel is available when the connection attempt finishes.");
   if(!ui.busy){ui.accepted=false;DestroyWindow(window);}
   return 0;
  }
  if(id==RGB_IDC_BACK&&!ui.busy){
   ui.loginPage=false;
   uiStatus("");
   layoutConnectWindow();
   SetFocus(GetDlgItem(window,RGB_IDC_COMPUTER));
   return 0;
  }
  if((id==RGB_IDC_CONNECT||id==IDOK)&&!ui.loginPage&&!ui.busy){
   char error[200];
   if(!collectConnection(error,sizeof error)){uiStatus(error);return 0;}
   collectOptions();
   rememberRecent(ui.settings->host);
   ui.loginPage=true;
   ui.expanded=false;
   uiStatus(ui.settings->key[0]?"Access key loaded. Choose Login to start the session.":"");
   layoutConnectWindow();
   SetFocus(GetDlgItem(window,RGB_IDC_KEY));
   SendDlgItemMessageA(window,RGB_IDC_KEY,EM_SETSEL,0,-1);
   return 0;
  }
  if((id==RGB_IDC_LOGIN||(id==IDOK&&ui.loginPage))&&!ui.busy){beginLogin();return 0;}
  return 0;
 }
 case WM_CONNECT_DONE:
  if(ui.worker){CloseHandle(ui.worker);ui.worker=nullptr;}
  setBusy(false);
  if(wParam){
   ui.settings->socket=(SOCKET)lParam;
   ui.pending=INVALID_SOCKET;
   saveSettings(ui.settings);
   ui.accepted=true;
   DestroyWindow(window);
  }else{
   const char *error=lParam?(const char*)lParam:"The connection failed.";
   uiStatus(error);
   if(lParam)HeapFree(GetProcessHeap(),0,(void*)lParam);
   SetFocus(GetDlgItem(window,RGB_IDC_KEY));
  }
  return 0;
 case WM_CLOSE:
  if(!ui.busy){ui.accepted=false;DestroyWindow(window);}
  return 0;
 case WM_DESTROY:
  if(ui.font){DeleteObject(ui.font);ui.font=nullptr;}
  if(ui.titleFont){DeleteObject(ui.titleFont);ui.titleFont=nullptr;}
  return 0;
 }
 return DefWindowProcA(window,message,wParam,lParam);
}

static bool showConnectDialog(HINSTANCE instance,ConnectSettings *settings){
 using DpiFn=UINT(WINAPI*)();
 auto getDpi=(DpiFn)GetProcAddress(GetModuleHandleA("user32.dll"),"GetDpiForSystem");
 uiDpi=getDpi?int(getDpi()):96;
 if(uiDpi<96)uiDpi=96;
 INITCOMMONCONTROLSEX controls={sizeof controls,ICC_TAB_CLASSES|ICC_STANDARD_CLASSES};
 InitCommonControlsEx(&controls);
 memset(&ui,0,sizeof ui);
 ui.instance=instance;
 ui.settings=settings;
 ui.pending=INVALID_SOCKET;
 settings->socket=INVALID_SOCKET;
 loadSavedSettings(settings);
 applyCommandLine(settings);
 ui.font=CreateFontA(-S(12),0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,"Segoe UI");
 ui.titleFont=CreateFontA(-S(20),0,0,0,FW_SEMIBOLD,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,"Segoe UI");
 WNDCLASSA cls={};
 cls.lpfnWndProc=connectProc;
 cls.hInstance=instance;
 cls.hCursor=LoadCursor(nullptr,IDC_ARROW);
 cls.hbrBackground=(HBRUSH)(COLOR_BTNFACE+1);
 cls.lpszClassName="RGBDeskConnect";
 cls.hIcon=LoadIcon(nullptr,IDI_APPLICATION);
 RegisterClassA(&cls);
 RECT want={0,0,S(480),S(236)};
 AdjustWindowRectEx(&want,WS_OVERLAPPED|WS_CAPTION|WS_SYSMENU|WS_MINIMIZEBOX,FALSE,0);
 int width=want.right-want.left,height=want.bottom-want.top;
 int x=(GetSystemMetrics(SM_CXSCREEN)-width)/2,y=(GetSystemMetrics(SM_CYSCREEN)-height)/2;
 HWND window=CreateWindowExA(0,"RGBDeskConnect","RGBDesk - Remote Desktop Connection",WS_OVERLAPPED|WS_CAPTION|WS_SYSMENU|WS_MINIMIZEBOX,x,y,width,height,nullptr,nullptr,instance,nullptr);
 if(!window)return false;
 ShowWindow(window,SW_SHOW);
 UpdateWindow(window);
 MSG message;
 while(IsWindow(window)&&GetMessage(&message,nullptr,0,0)>0){
  if(message.message==WM_KEYDOWN&&message.wParam==VK_RETURN){
   SendMessage(window,WM_COMMAND,ui.loginPage?RGB_IDC_LOGIN:RGB_IDC_CONNECT,0);
   continue;
  }
  if(message.message==WM_KEYDOWN&&message.wParam==VK_ESCAPE){
   SendMessage(window,WM_COMMAND,RGB_IDC_CANCEL,0);
   continue;
  }
  if(!IsDialogMessage(window,&message)){TranslateMessage(&message);DispatchMessage(&message);}
 }
 if(ui.pending!=INVALID_SOCKET){closesocket(ui.pending);ui.pending=INVALID_SOCKET;}
 return ui.accepted&&settings->socket!=INVALID_SOCKET;
}
