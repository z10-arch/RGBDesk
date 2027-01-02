// Fullscreen connection bar modeled on the Windows Remote Desktop bar:
// drag it along the top, resize its width, pin it, or release it so it hides.
#pragma once

static HWND sessionBar;
static bool viewerFull=false, barPinned=true, barShown=false, barTracking=false, pointerOnBar=false;
static RECT viewerSaved{};
static int barHover=-1, barLeft=-1, barWidth=420, barPress=-1, barResize=0;
static bool barDragging=false;
static POINT barDragFrom{};
static int barDragLeft=0, barDragWidth=420;
static ULONGLONG barHideAt=0;
static HFONT barFont;
enum { barPin=0, barMin=1, barRestore=2, barClose=3 };

static void sessionBarTitle(char *out,int cap){
 snprintf(out,cap,"RGBDesk   %s",session.host[0]?session.host:"Remote Desktop");
}

static int barMinWidth(){return 196;}

static RECT barButtonRect(int width,int button){
 int size=28, top=2, right=width-6;
 if(button==barClose)return {right-size,top,right,top+size};
 if(button==barRestore)return {right-size*2-2,top,right-size-2,top+size};
 if(button==barMin)return {right-size*3-4,top,right-size*2-4,top+size};
 return {8,top,8+size,top+size};
}

static int barHit(HWND bar,int x,int y){
 RECT client;GetClientRect(bar,&client);
 for(int button=barPin;button<=barClose;button++){
  RECT hit=barButtonRect(client.right,button);
  if(x>=hit.left&&x<hit.right&&y>=hit.top&&y<hit.bottom)return button;
 }
 return -1;
}

static void shapeSessionBar(int width,int height);

static void monitorBox(RECT *monitor){
 MONITORINFO info={sizeof info};
 GetMonitorInfo(MonitorFromWindow(win,MONITOR_DEFAULTTONEAREST),&info);
 *monitor=info.rcMonitor;
}

static void placeSessionBar(){
 if(!sessionBar||!win)return;
 RECT monitor;monitorBox(&monitor);
 int screen=monitor.right-monitor.left;
 if(barWidth<barMinWidth())barWidth=barMinWidth();
 if(barWidth>screen-8)barWidth=screen-8;
 if(barLeft<0)barLeft=monitor.left+(screen-barWidth)/2;
 if(barLeft<monitor.left)barLeft=monitor.left;
 if(barLeft+barWidth>monitor.right)barLeft=monitor.right-barWidth;
 int height=32;
 SetWindowPos(sessionBar,HWND_TOPMOST,barLeft,monitor.top,barWidth,height,SWP_NOACTIVATE);
 shapeSessionBar(barWidth,height);
}

static void shapeSessionBar(int width,int height){
 if(!sessionBar)return;
 HRGN top=CreateRectRgn(0,0,width,height-10);
 HRGN round=CreateRoundRectRgn(0,0,width+1,height+1,14,14);
 CombineRgn(top,top,round,RGN_OR);
 DeleteObject(round);
 SetWindowRgn(sessionBar,top,TRUE);
}

static void showSessionBar(bool show){
 if(!sessionBar)return;
 barShown=show&&viewerFull;
 if(barShown){
  placeSessionBar();
  ShowWindow(sessionBar,SW_SHOWNOACTIVATE);
 }else{
  pointerOnBar=false;
  barHideAt=0;
  ShowWindow(sessionBar,SW_HIDE);
  SetWindowPos(sessionBar,nullptr,-32000,-32000,0,0,SWP_NOSIZE|SWP_NOZORDER|SWP_NOACTIVATE|SWP_HIDEWINDOW);
 }
}

static void armSessionBarWatch(){
 if(win&&viewerFull&&!barPinned)SetTimer(win,5,200,nullptr);
 else if(win)KillTimer(win,5);
}

static void syncSessionBar(){
 if(!viewerFull){showSessionBar(false);KillTimer(win,5);return;}
 showSessionBar(barPinned||barShown);
 armSessionBarWatch();
}

static void revealSessionBar(){
 if(!viewerFull)return;
 barHideAt=0;
 showSessionBar(true);
 armSessionBarWatch();
}

static void setViewerFullscreen(HWND window,bool full){
 if(full&&!viewerFull)GetWindowRect(window,&viewerSaved);
 viewerFull=full;
 MONITORINFO monitor={sizeof monitor};
 GetMonitorInfo(MonitorFromWindow(window,MONITOR_DEFAULTTONEAREST),&monitor);
 RECT rect=full?monitor.rcMonitor:viewerSaved;
 if(!full&&(rect.right<=rect.left||rect.bottom<=rect.top)){
  rect=monitor.rcWork;
 }
 SetWindowLong(window,GWL_STYLE,full?(WS_POPUP|WS_VISIBLE):(WS_OVERLAPPEDWINDOW|WS_VISIBLE));
 SetWindowPos(window,HWND_TOP,rect.left,rect.top,rect.right-rect.left,rect.bottom-rect.top,SWP_FRAMECHANGED|SWP_SHOWWINDOW);
 barShown=full;
 syncSessionBar();
}

static void drawBarButton(HDC dc,RECT hit,int button,bool hot){
 HBRUSH brush=CreateSolidBrush(button==barClose&&hot?RGB(196,43,28):hot?RGB(64,64,64):RGB(32,32,32));
 FillRect(dc,&hit,brush);DeleteObject(brush);
 HPEN pen=CreatePen(PS_SOLID,1,RGB(235,235,235));
 HGDIOBJ oldPen=SelectObject(dc,pen);
 HGDIOBJ oldBrush=SelectObject(dc,GetStockObject(NULL_BRUSH));
 int cx=(hit.left+hit.right)/2, cy=(hit.top+hit.bottom)/2;
 if(button==barPin){
  if(barPinned){
   MoveToEx(dc,cx,cy-6,nullptr);LineTo(dc,cx,cy+7);
   MoveToEx(dc,cx-5,cy-2,nullptr);LineTo(dc,cx+5,cy-2);
   MoveToEx(dc,cx-4,cy-6,nullptr);LineTo(dc,cx+4,cy-6);
  }else{
   MoveToEx(dc,cx-6,cy,nullptr);LineTo(dc,cx+7,cy);
   MoveToEx(dc,cx-2,cy-5,nullptr);LineTo(dc,cx-2,cy+5);
   MoveToEx(dc,cx-6,cy-4,nullptr);LineTo(dc,cx-6,cy+4);
  }
 }else if(button==barMin){
  MoveToEx(dc,cx-6,cy+4,nullptr);LineTo(dc,cx+6,cy+4);
 }else if(button==barRestore){
  if(viewerFull)Rectangle(dc,cx-5,cy-4,cx+6,cy+6);
  else Rectangle(dc,cx-6,cy-5,cx+6,cy+6);
 }else{
  MoveToEx(dc,cx-5,cy-5,nullptr);LineTo(dc,cx+6,cy+6);
  MoveToEx(dc,cx+5,cy-5,nullptr);LineTo(dc,cx-6,cy+6);
 }
 SelectObject(dc,oldBrush);SelectObject(dc,oldPen);DeleteObject(pen);
}

static void finishBarDrag(){
 if(barDragging||barResize){
  barDragging=false;barResize=0;
  if(GetCapture()==sessionBar)ReleaseCapture();
 }
}

static LRESULT CALLBACK sessionBarProc(HWND bar,UINT message,WPARAM wParam,LPARAM lParam){
 switch(message){
 case WM_PAINT:{
  PAINTSTRUCT paint;HDC dc=BeginPaint(bar,&paint);
  RECT client;GetClientRect(bar,&client);
  HBRUSH background=CreateSolidBrush(RGB(32,32,32));
  FillRect(dc,&client,background);DeleteObject(background);
  for(int button=barPin;button<=barClose;button++)drawBarButton(dc,barButtonRect(client.right,button),button,barHover==button);
  char title[160];sessionBarTitle(title,sizeof title);
  SetBkMode(dc,TRANSPARENT);SetTextColor(dc,RGB(245,245,245));
  HGDIOBJ old=SelectObject(dc,barFont?barFont:GetStockObject(DEFAULT_GUI_FONT));
  RECT text={44,0,client.right-100,client.bottom};
  DrawTextA(dc,title,-1,&text,DT_LEFT|DT_SINGLELINE|DT_VCENTER|DT_END_ELLIPSIS);
  SelectObject(dc,old);
  EndPaint(bar,&paint);
  return 0;
 }
 case WM_LBUTTONDOWN:{
  int x=short(LOWORD(lParam)), y=short(HIWORD(lParam));
  barPress=barHit(bar,x,y);
  barDragging=false;barResize=0;
  if(barPress<0){
   RECT client;GetClientRect(bar,&client);
   GetCursorPos(&barDragFrom);
   barDragLeft=barLeft;barDragWidth=barWidth;
   if(x<=6)barResize=-1;
   else if(x>=client.right-6)barResize=1;
   else barDragging=true;
   SetCapture(bar);
  }
  pointerOnBar=true;barHideAt=0;
  return 0;
 }
 case WM_MOUSEMOVE:{
  int x=short(LOWORD(lParam)), y=short(HIWORD(lParam));
  if(barDragging||barResize){
   POINT now;GetCursorPos(&now);
   int dx=now.x-barDragFrom.x;
   RECT monitor;monitorBox(&monitor);
   if(barDragging){
    barLeft=barDragLeft+dx;
   }else if(barResize<0){
    int right=barDragLeft+barDragWidth;
    barLeft=barDragLeft+dx;
    barWidth=right-barLeft;
    if(barWidth<barMinWidth()){barWidth=barMinWidth();barLeft=right-barWidth;}
   }else{
    barWidth=barDragWidth+dx;
   }
   if(barWidth>monitor.right-monitor.left-8)barWidth=monitor.right-monitor.left-8;
   placeSessionBar();
   return 0;
  }
  int hit=barHit(bar,x,y);
  if(hit!=barHover){barHover=hit;InvalidateRect(bar,nullptr,FALSE);}
  pointerOnBar=true;barHideAt=0;
  if(!barTracking){
   TRACKMOUSEEVENT track={sizeof track,TME_LEAVE,bar,0};
   TrackMouseEvent(&track);barTracking=true;
  }
  return 0;
 }
 case WM_MOUSELEAVE:
  barTracking=false;pointerOnBar=false;barHover=-1;InvalidateRect(bar,nullptr,FALSE);
  if(viewerFull&&!barPinned&&!barDragging&&!barResize)barHideAt=GetTickCount64()+700;
  return 0;
 case WM_LBUTTONUP:{
  int hit=barHit(bar,short(LOWORD(lParam)),short(HIWORD(lParam)));
  bool dragged=barDragging||barResize;
  finishBarDrag();
  if(dragged){barPress=-1;return 0;}
  if(hit>=0&&hit==barPress){
   if(hit==barPin){
    barPinned=!barPinned;
    barShown=true;
    pointerOnBar=true;
    showSessionBar(true);
    if(!barPinned)barHideAt=GetTickCount64()+900;
    armSessionBarWatch();
    InvalidateRect(bar,nullptr,FALSE);
   }else if(hit==barMin){
    showSessionBar(false);
    ShowWindow(win,SW_MINIMIZE);
   }else if(hit==barRestore){
    setViewerFullscreen(win,!viewerFull);
   }else if(hit==barClose){
    DestroyWindow(win);
   }
  }
  barPress=-1;
  return 0;
 }
 case WM_CAPTURECHANGED:
  barDragging=false;barResize=0;
  return 0;
 case WM_SETCURSOR:{
  POINT point;GetCursorPos(&point);ScreenToClient(bar,&point);
  RECT client;GetClientRect(bar,&client);
  if(barHit(bar,point.x,point.y)<0&&(point.x<=6||point.x>=client.right-6))
   SetCursor(LoadCursor(nullptr,IDC_SIZEWE));
  else SetCursor(LoadCursor(nullptr,IDC_ARROW));
  return TRUE;
 }
 }
 return DefWindowProcA(bar,message,wParam,lParam);
}

static void createSessionBar(HINSTANCE instance){
 barFont=CreateFontA(-13,0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,"Segoe UI");
 WNDCLASSA cls={};
 cls.lpfnWndProc=sessionBarProc;
 cls.hInstance=instance;
 cls.hCursor=LoadCursor(nullptr,IDC_ARROW);
 cls.lpszClassName="RGBDeskBar";
 RegisterClassA(&cls);
 sessionBar=CreateWindowExA(WS_EX_TOPMOST|WS_EX_TOOLWINDOW|WS_EX_NOACTIVATE,"RGBDeskBar","",WS_POPUP,0,0,barWidth,32,win,nullptr,instance,nullptr);
}

static bool cursorOnSessionBar(POINT point){
 if(!sessionBar||!barShown)return false;
 RECT rect;GetWindowRect(sessionBar,&rect);
 return point.x>=rect.left&&point.x<rect.right&&point.y>=rect.top&&point.y<rect.bottom;
}

static void sessionBarWatch(){
 if(!viewerFull||barPinned){if(win)KillTimer(win,5);return;}
 if(barDragging||barResize){armSessionBarWatch();return;}
 POINT point;GetCursorPos(&point);
 RECT monitor;monitorBox(&monitor);
 bool atTop=point.y<=monitor.top+2&&point.x>=monitor.left&&point.x<monitor.right;
 if(atTop||cursorOnSessionBar(point)||pointerOnBar){
  barHideAt=0;
  if(!barShown)showSessionBar(true);
 }else if(barShown){
  ULONGLONG now=GetTickCount64();
  if(!barHideAt)barHideAt=now+700;
  else if(now>=barHideAt)showSessionBar(false);
 }
 armSessionBarWatch();
}

static void sessionBarMouse(HWND window,int y){
 (void)window;(void)y;
 if(!viewerFull||barPinned)return;
 sessionBarWatch();
}

static void sessionBarTimer(){
 sessionBarWatch();
}
