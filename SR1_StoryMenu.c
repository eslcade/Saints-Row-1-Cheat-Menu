/*
 * SR1 Story Menu v2 - Saints Row (2006), XEX Recomp, Windows x64.
 * Only the local single-player SaintsRow.exe with its assets directory.
 * F5/F6 toggle measured health and stamina, F7 grants ten bars, F8 samples.
 * Insert shows/hides this separate window. No DLL or game-file modifications.
 */
#include "meter.h"
#ifdef _WIN32
#define _WIN32_WINNT 0x0601
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <tlhelp32.h>
#else
#include "api.h"
#endif

typedef struct { Match m; int ready,on; } Slot;
static Slot slots[3];
static HWND win;
static HANDLE reader,writer;
static DWORD gameID;
static WCHAR pathBuf[32768];
static PROCESSENTRY32W pe;
static Learning learn;
static int setting=-1,work,bars,failed,tip;
static U mapped[WORDS],segIndex,narrowRead,narrowKeep;
static Address cursor,scanned;
static DWORD registered;
static unsigned long long nextCheck,refreshAt,lastAdd;
static const char *status="Launch Saints Row and load a single-player save.";
static const char *titles[3]={"Infinite health","Unlimited sprint","+10 respect bars"};
static void refresh(void){if(win)InvalidateRect(win,NULL,0);}
static void report(const char *s,int warn){status=s;failed=warn;refresh();}
static void dispose(void *p){ if(p)HeapFree(GetProcessHeap(),0,p); }
static void releaseSamples(void){
    dispose(learn.blocks);dispose(learn.list);dispose(learn.items);
    learn.blocks=NULL;learn.list=NULL;learn.items=NULL;
    learn.runs=learn.segments=learn.matches=0;learn.stage=learn.extra=0;
    work=0;setting=-1;tip=0;
}
static void resetAll(void){
    releaseSamples();
    for(int k=0;k<3;k++)slots[k].ready=slots[k].on=0;
    if(writer){CloseHandle(writer);writer=NULL;}
    lastAdd=0;
}
static void disconnect(void){
    resetAll();
    if(reader)CloseHandle(reader);
    reader=NULL;gameID=0;
}
static int alive(void){return reader && WaitForSingleObject(reader,0)==258;}
static int sameGame(HANDLE h){
    DWORD len=32768;
    if(!QueryFullProcessImageNameW(h,0,pathBuf,&len)||!len||len>32754)return 0;
    U i=len;
    while(i && pathBuf[i-1]!='\\' && pathBuf[i-1]!='/')i--;
    if(!i||lstrcmpiW(pathBuf+i,L"SaintsRow.exe")!=0)return 0;
    const WCHAR *assets=L"assets";
    for(U j=0;j<=6;j++)pathBuf[i+j]=assets[j];
    DWORD f=GetFileAttributesW(pathBuf);
    return f!=0xffffffffu && (f&16);
}
static void connectGame(void){
    HANDLE snap=CreateToolhelp32Snapshot(2,0);
    if(snap==INVALID_HANDLE_VALUE){report("Windows could not list running games. Retrying automatically.",1);return;}
    pe.dwSize=sizeof(pe);DWORD id=0;int count=0;
    if(Process32FirstW(snap,&pe))do{
        if(lstrcmpiW(pe.szExeFile,L"SaintsRow.exe")==0){id=pe.th32ProcessID;count++;}
    }while(Process32NextW(snap,&pe));
    CloseHandle(snap);
    if(count!=1){
        report(count?"More than one game detected. Close the extra copy.":"Open XEX Recomp and load your story save. This window will connect automatically.",count>1);
        return;
    }
    HANDLE h=OpenProcess(0x100000|0x400|0x10,0,id);
    if(!h || !sameGame(h)){
        if(h)CloseHandle(h);
        report("Check for assets beside SaintsRow.exe. Run both apps as the same normal Windows user.",1);
        return;
    }
    reader=h;gameID=id;
    report("Choose Set up on one row. Follow the prompts to identify its meter before using it.",0);
}
static int permission(void){
    if(!alive())return 0;
    if(writer)return 1;
    HANDLE h=OpenProcess(0x100000|0x400|0x28,0,gameID);
    if(!h)return 0;
    if(!sameGame(h)||!alive()){CloseHandle(h);return 0;}
    writer=h;return 1;
}
static int activeApp(void) {
    HWND front=GetForegroundWindow();
    if(front==win)return 1;
    DWORD id=0;
    if(front)GetWindowThreadProcessId(front,&id);
    return gameID && gameID==id;
}
static int region(Address a,MEMORY_BASIC_INFORMATION *r){
    return VirtualQueryEx(reader,(const void*)a,r,sizeof(*r))==sizeof(*r);
}
static int usable(const MEMORY_BASIC_INFORMATION *r){
    return r->State==0x1000 && r->Protect==4 &&
        (r->Type==0x20000 || r->Type==0x40000 || r->Type==0x1000000);
}
static int stillThere(Address a,Address pool,U bytes){
    MEMORY_BASIC_INFORMATION r;
    return region(a,&r)&&usable(&r)&&(Address)r.AllocationBase==pool &&
        a>=(Address)r.BaseAddress && a+bytes<=(Address)r.BaseAddress+r.RegionSize;
}
static int sample(const Match *m,U *v){
    SIZE_T got=0;
    return stillThere(m->addr,m->pool,4) && ReadProcessMemory(reader,(void*)m->addr,v,4,&got) && got==4;
}
static void forget(int k,const char *text){
    slots[k].ready=slots[k].on=0;report(text,1);
}
/* Sole write site: four bytes, current verified allocation, selected SR1
   statistic and a recent read. Never changes permissions, code or pointers. */
static void apply(int k){
    Slot *s=slots+k;
    if(setting>=0 || !s->ready || (k!=REP&&!s->on) || !activeApp() || !alive())return;
    U now=0,next=0,again=0;
    if(!sample(&s->m,&now)){
        forget(k,"The meter moved. Set up that row again in free roam.");return;
    }
    int result=desired(k,&s->m,now,&next);
    if(result==LIMIT){report("Skipped. Another 10 bars would reach or exceed x99, which can cause a crash.",1);return;}
    if(result==BAD){forget(k,"Value out of range. That row stopped. Recheck it after loading or respawning.");return;}
    if(result!=CHANGE)return;
    if(!permission()){s->on=0;report("Windows did not allow the edit. Run both apps as the same user.",1);return;}
    if(!sample(&s->m,&again)||again!=now){
        if(k==REP)report("Respect was changing. Wait until the meter settles and press F7 again.",1);
        return;
    }
    SIZE_T sent=0;
    if(!WriteProcessMemory(writer,(void*)s->m.addr,&next,4,&sent)||sent!=4){
        forget(k,"Could not update the meter. No further edits on that row.");return;
    }
    if(k==REP){
        if(!sample(&s->m,&again)||again!=next){
            forget(k,"The game did not retain the change. Check the meter before trying again.");return;
        }
        s->m.last=next;lastAdd=GetTickCount64();
        report("Added 20,000 points. Check the purple meter. The HUD may refresh on the next gain.",0);
    }
}
static void stopSetup(const char *reason){
    releaseSamples();report(reason,1);
}
static void tooMany(void){
    stopSetup("Too many matches. Try again after loading a story save in a quiet area.");
}
static void noMatch(void){
    stopSetup("No match. Check the meter and retry without other mods. This build may use a different layout.");
}
static void begin(int k){
    if(!alive()){report("Load a story save and wait for the green connection light.",1);return;}
    if(setting>=0)return;
    /* A scan needs normal meter movement. Both locks stay off until re-enabled. */
    slots[0].on=slots[1].on=0;slots[k].ready=0;
    setting=k;learn.kind=k;learn.stage=learn.extra=0;tip=failed=0;refresh();
}
static void useControl(int k){
    if(setting>=0 || !alive())return;
    Slot *s=slots+k;
    if(!s->ready){begin(k);return;}
    if(k==REP) {
        if(lastAdd && GetTickCount64()-lastAdd<900)return;
        apply(REP);return;
    }
    if(!s->on && !permission()){report("Windows did not allow updates. Check both apps are running as the same user.",1);return;}
    s->on=!s->on;
    if(k==HP)report(s->on?"Health refill on. A lethal hit can still kill you before a refill.":"Health refill off. Normal damage and recovery apply.",0);
    else report(s->on?"Stamina refill on. Sprint at normal speed without waiting to recharge.":"Stamina refill off. Your normal sprint limit applies.",0);
}
static void captureStep(void){
    if(work || setting<0 || !alive())return;
    if(learn.stage==0){
        learn.bars=bars;
        learn.blocks=HeapAlloc(GetProcessHeap(),0,sizeof(Segment)*MAX_SEGMENTS);
        learn.list=HeapAlloc(GetProcessHeap(),0,sizeof(Run)*MAX_RUNS);
        learn.items=HeapAlloc(GetProcessHeap(),0,sizeof(Match)*MAX_MATCH);
        if(!learn.blocks||!learn.list||!learn.items){stopSetup("Insufficient memory. Close other apps and retry.");return;}
        scanned=cursor=0;work=1;
    }else if(learn.stage==1){
        segIndex=0;work=2;
    }else{
        narrowRead=narrowKeep=0;work=3;
    }
    refreshAt=0;refresh();
}
static void finishNarrow(void){
    learn.matches=narrowKeep;
    if(!learn.matches){noMatch();return;}
    int done=0;
    if(setting==REP){
        if(learn.extra==1){learn.extra=2;}
        else if(learn.matches==1)done=1;
        else {
            int canSpend=1;
            for(U i=0;i<learn.matches;i++)if(decode(learn.items[i].last,learn.items[i].fmt)<BAR)canSpend=0;
            learn.extra=canSpend && !learn.bars && learn.extra!=2?1:3;
        }
        learn.stage++;
    }else{
        if(learn.stage==2)learn.stage=3;
        else if(learn.stage==3)learn.stage=4;
        else if(learn.stage==4)learn.stage=5;
        else if(learn.matches==1)done=1;
        else learn.stage=4;
    }
    if(done) {
        Match *m=learn.items;
        U check=0;
        if(!sample(m,&check)||check!=m->last){noMatch();return;}
        for(int i=0;i<3;i++)if(slots[i].ready&&slots[i].m.addr==m->addr){
            stopSetup("This overlaps another meter. Reset and repeat the steps with only one meter changing.");return;
        }
        slots[setting].m=*m;slots[setting].ready=1;
        releaseSamples();
        report("Setup complete for this row. Try its control and check the HUD. Reset if anything looks wrong.",0);
        return;
    }
    if(++tip>11){stopSetup("Several values still match. No change made. Try another free-roam location.");return;}
    work=0;refresh();
}
static void scanTick(void) {
    SIZE_T got;
    if(work==1){
        U visited=0;
        for(int n=0;n<4096 && visited<32u*1024*1024;n++) {
            MEMORY_BASIC_INFORMATION r;
            if(cursor>=0x800000000000ULL || !region(cursor,&r)) {
                if(!learn.segments){noMatch();return;}
                work=0;learn.stage=1;refresh();return;
            }
            Address end=(Address)r.BaseAddress+r.RegionSize;
            if(end<=cursor){noMatch();return;}
            if(!usable(&r)){cursor=end;continue;}
            while(cursor<end && visited<32u*1024*1024){
                U bytes=(end-cursor>4*WORDS)?4*WORDS:(U)(end-cursor);
                got=0;
                if(ReadProcessMemory(reader,(void*)cursor,mapped,bytes,&got) && got==bytes &&
                    !capture(&learn,cursor,(Address)r.AllocationBase,mapped,bytes/4)){tooMany();return;}
                visited+=bytes;scanned+=bytes;cursor+=bytes;
                if(scanned>8192ULL*1024*1024){tooMany();return;}
            }
        }
    }else if(work==2){
        U count=0;
        while(segIndex<learn.segments && count<24u*1024*1024){
            Segment *p=learn.blocks+segIndex++;U bytes=p->n*4;count+=bytes;got=0;
            if(stillThere(p->addr,p->pool,bytes) &&
               ReadProcessMemory(reader,(void*)p->addr,mapped,bytes,&got) && got==bytes &&
               !compareBlock(&learn,p,mapped)){tooMany();return;}
        }
        if(segIndex>=learn.segments){
            dispose(learn.list);learn.list=NULL;dispose(learn.blocks);learn.blocks=NULL;
            if(!learn.matches){noMatch();return;}
            learn.stage=2;work=0;refresh();
        }
    }else if(work==3){
        U limit=narrowRead+2500;
        while(narrowRead<learn.matches && narrowRead<limit){
            Match *m=learn.items+narrowRead++;U value=0;
            if(sample(m,&value)&&nextChange(&learn,m,value)){
                m->last=value;learn.items[narrowKeep++]=*m;
            }
        }
        if(narrowRead==learn.matches)finishNarrow();
    }
}

/* Compact topmost panel. No hooks, injected code or overlays inside the game. */
enum { WIDTH=480,HEIGHT=582 };
enum { BG=RGB(18,17,25), PANEL=RGB(32,30,43), WELL=RGB(24,23,34),
       LIGHT=RGB(247,244,255), DARK=RGB(27,18,48), ACCENT=RGB(193,159,255),
       DIM=RGB(186,181,204), GOOD=RGB(128,232,192), BADGE=RGB(55,50,73),
       WARNING=RGB(255,188,123), OUTLINE=RGB(66,61,85) };
static int dpi=96;
static HDC dc;
static HFONT normal,medium,bold,big,tiny;
static HCURSOR arrow;
static int px(int n){return (n*dpi+48)/96;}
static HFONT font(int n,int weight){
    return CreateFontA(-px(n),0,0,0,weight,0,0,0,1,0,0,5,0,"Segoe UI");
}
static void shape(int x,int y,int w,int h,int radius,U color) {
    HBRUSH brush=CreateSolidBrush(color);
    HGDIOBJ old=SelectObject(dc,brush);
    RoundRect(dc,px(x),px(y),px(x+w),px(y+h),px(radius*2),px(radius*2));
    SelectObject(dc,old);DeleteObject(brush);
}
static void label(int x,int y,int w,int h,const char *s,HFONT type,U color,UINT format) {
    RECT r={px(x),px(y),px(x+w),px(y+h)};
    SetTextColor(dc,color);SelectObject(dc,type);DrawTextA(dc,s,-1,&r,DT_NOPREFIX|format);
}
static void mid(int x,int y,int w,int h,const char *s,HFONT type,U color){
    label(x,y,w,h,s,type,color,DT_CENTER|DT_SINGLELINE|DT_VCENTER);
}
static void line(int x,int y,int w,int h,const char *s,HFONT type,U color){
    label(x,y,w,h,s,type,color,DT_LEFT|DT_SINGLELINE|DT_VCENTER);
}
static const char *digits(U n){
    static char buf[18];int j=17;buf[j]=0;
    do{buf[--j]=(char)('0'+n%10);n/=10;}while(n);
    return buf+j;
}
static const char *stepTitle(void){
    if(work==1)return "Reading starting value";
    if(work==2)return "Checking the first change";
    if(work==3)return "Comparing samples";
    if(setting==REP){
        if(learn.extra==1)return "Spend a bar to separate matches";
        if(learn.extra==2)return "Confirm the refund";
        if(learn.extra==3)return "One more tag needed";
        if(!learn.stage)return "How many full respect bars?";
        if(learn.bars)return learn.stage==1?"Spend one bar":"Get the bar back";
        return learn.stage==1?"Spray a new tag":"Spray another new tag";
    }
    switch(learn.stage){
    case 0:return setting==HP?"Health  /  Full bar":"Sprint  /  Full bar";
    case 1:return setting==HP?"Health  /  About 70%":"Sprint  /  About 70%";
    case 2:return setting==HP?"Health  /  About 30%":"Sprint  /  About 30%";
    case 3:return "Wait for a full bar";
    case 4:return tip>3?"Several matches  /  Repeat the loss":"Confirm with a second loss";
    default:return "Confirm at full strength";
    }
}
static const char *hint(void) {
    if(work)return "Keep the game paused until this finishes. You can cancel without changing any values.";
    if(setting==REP) {
        if(learn.extra==1||(!learn.extra&&learn.stage==1&&learn.bars))
            return "Start a mission that costs one bar. Pause before earning any respect. Press F8 after the bar drops.";
        if(learn.extra==2||(!learn.extra&&learn.stage==2&&learn.bars))
            return "Cancel that mission. Once the bar is refunded, pause and press F8. Avoid other respect gains.";
        if(!learn.stage)return "Enter the current purple multiplier below. Ignore partial fill. Use 0 if blank. Press F8 in free roam.";
        return "Spray one unused gang tag, then pause and press F8. Keep the same outfit and avoid other gains.";
    }
    if(!learn.stage)return setting==HP?
        "Let the red health bar fill completely. Pause, then press F8 to take a sample.":
        "Stand still until stamina is full. Pause, then press F8 to take a sample.";
    if(learn.stage==1)return setting==HP?
        "Take a little damage. Pause with 60-90% health left. Press F8 and keep the game paused.":
        "Sprint until 60-90% stamina remains. Pause, press F8 and keep the game paused.";
    if(learn.stage==2)return setting==HP?
        "Take more damage. Pause with 15-40% of the red bar left. Press F8 before it recovers.":
        "Sprint until only 15-40% stamina remains. Pause and press F8 before it recovers.";
    if(learn.stage==4)return setting==HP?
        "Take some damage again. Pause with roughly half your health left and press F8.":
        "Sprint again. Pause at roughly half stamina and press F8.";
    return setting==HP?"Recover to full health. Wait two seconds, pause and press F8.":"Stop sprinting. Once stamina is full, wait two seconds, pause and press F8.";
}
static void paintPanel(void) {
    RECT area={0,0,px(WIDTH),px(HEIGHT)};
    HBRUSH bg=CreateSolidBrush(BG);FillRect(dc,&area,bg);DeleteObject(bg);
    SelectObject(dc,GetStockObject(8)); SetBkMode(dc,1);
    shape(20,20,6,40,3,ACCENT);
    line(39,16,250,18,"SAINTS ROW  /  2006",tiny,ACCENT);
    line(38,30,248,38,"Story menu",big,LIGHT);
    shape(316,23,144,33,16,PANEL);
    shape(329,36,8,8,4,reader?GOOD:WARNING);
    mid(340,24,109,30,reader?"CONNECTED":"WAITING",tiny,reader?GOOD:WARNING);
    const char *key[3]={"F5","F6","F7"};
    const char *desc[3]={"Refill after damage","Keep stamina full","One grant per press"};
    for(int k=0;k<3;k++){
        int y=83+78*k;
        Slot *s=slots+k;
        int active=setting==k;
        int enabled=reader && setting<0;
        shape(20,y,440,69,12,active?OUTLINE:PANEL);
        shape(34,y+17,42,35,8,active?DARK:BADGE);
        mid(34,y+17,42,35,key[k],medium,(registered&(1u<<k))?LIGHT:DIM);
        line(90,y+9,226,27,titles[k],bold,active||enabled?LIGHT:DIM);
        line(90,y+35,226,22,active?"In setup":desc[k],normal,active?ACCENT:DIM);
        if(active){
            mid(325,y+16,120,37,"Setting up",medium,ACCENT);
        }else if(!s->ready || k==REP){
            U fill=s->ready && enabled?ACCENT:BADGE;
            shape(325,y+16,120,37,9,fill);
            mid(325,y+16,120,37,s->ready?"Give +10":"Set up",medium,
                !enabled?DIM:s->ready?DARK:LIGHT);
        }else{
            line(341,y+17,44,36,s->on?"ON":"OFF",tiny,s->on?GOOD:DIM);
            shape(385,y+19,58,31,16,s->on?GOOD:BADGE);
            shape(s->on?415:389,y+23,23,23,12,s->on?DARK:LIGHT);
        }
    }
    shape(20,323,440,172,13,WELL);
    if(setting<0) {
        line(37,334,408,24,failed?"CHECK SETUP":reader?"SINGLE PLAYER":"WAITING FOR SAINTSROW.EXE",tiny,failed?WARNING:ACCENT);
        label(37,365,406,70,status,medium,LIGHT,DT_WORDBREAK);
        line(37,438,246,19,"Reset before loading a save.",normal,DIM);
        line(37,457,246,20,"Use windowed or borderless.",normal,DIM);
        shape(315,435,128,41,10,BADGE);
        mid(315,435,128,41,"Reset all",medium,LIGHT);
    }else{
        line(37,332,408,31,stepTitle(),bold,ACCENT);
        label(37,367,405,65,hint(),medium,LIGHT,DT_WORDBREAK);
        if(work){
            line(37,438,92,34,"Checking",normal,DIM);
            mid(117,438,61,34,digits(work==1?(U)(scanned>>20):work==2?segIndex:narrowRead),medium,LIGHT);
            line(185,438,100,34,work==1?"MB":work==2?"blocks":"matches",normal,DIM);
        }else{
            shape(37,435,144,41,9,ACCENT);
            mid(37,435,144,41,"F8   Sample",medium,DARK);
            if(setting==REP && learn.stage==0){
                shape(194,435,37,41,9,BADGE);mid(194,435,37,41,"-",bold,LIGHT);
                mid(231,435,46,41,digits((U)bars),bold,LIGHT);
                shape(277,435,37,41,9,BADGE);mid(277,435,37,41,"+",bold,LIGHT);
            }else if(learn.stage>=2){
                mid(182,436,66,39,digits(learn.matches),medium,LIGHT);
                line(252,436,78,39,learn.matches==1?"match":"matches",normal,DIM);
            }
        }
        shape(334,435,109,41,9,BADGE);mid(334,435,109,41,"Cancel",medium,LIGHT);
    }
    line(23,506,433,23,"INSERT   Show / hide      END   Reset      F8   Sample",normal,DIM);
    if(reader && activeApp() && (registered&63)!=63)
        line(23,535,436,24,"A hotkey is in use. Click the controls instead.",normal,WARNING);
    else line(23,535,436,24,"Experimental   /   Back up your save before use.",normal,WARNING);
}
static void paint(void) {
    PAINTSTRUCT ps;HDC target=BeginPaint(win,&ps);
    dc=CreateCompatibleDC(target);
    HBITMAP bitmap=CreateCompatibleBitmap(target,px(WIDTH),px(HEIGHT));
    HGDIOBJ old=SelectObject(dc,bitmap);
    paintPanel();
    BitBlt(target,0,0,px(WIDTH),px(HEIGHT),dc,0,0,0x00CC0020);
    SelectObject(dc,old);DeleteObject(bitmap);DeleteDC(dc);
    EndPaint(win,&ps);
}
static void action(int id) {
    if(id==4){
        if(IsIconic(win))ShowWindow(win,9);
        else if(!IsWindowVisible(win))ShowWindow(win,4);
        else ShowWindow(win,0);
        return;
    }
    if(id==5){
        resetAll();report("All controls off. Setup cleared. Previously added respect stays in your game.",0);return;
    }
    if(id==6 && setting>=0){releaseSamples();report("Setup canceled. Health and sprint are off.",0);return;}
    if(id==3){captureStep();return;}
    if(id>=0 && id<=2){
        if(setting<0 && !slots[id].ready && (!IsWindowVisible(win)||IsIconic(win)))ShowWindow(win,4);
        useControl(id);
    }
}
static void handleClick(int x,int y){
    if(x<20||x>460)return;
    if(setting<0){
        for(int k=0;k<3;k++)if(y>=83+78*k && y<152+78*k){action(k);return;}
        if(x>=315 && y>=435 && y<=476)action(5);
    }else if(y>=435&&y<=476){
        if(x>=334){action(6);return;}
        if(x>=37&&x<=181){action(3);return;}
        if(setting==REP&&!work&&learn.stage==0){
            if(x>=194&&x<=231 && bars>0)bars--;
            if(x>=277&&x<=314 && bars<89)bars++;
            refresh();
        }
    }
}
static int lastKeys=-1;
static void keys(int enabled){
    /* Register only the listed hotkeys and release them when other apps are active.
       Escape is registered only while focused on this window, not in game. */
    static const U vk[]={0x74,0x75,0x76,0x77,0x2D,0x23,0x1B};
    int want=enabled?63:0;
    if(enabled && setting>=0 && GetForegroundWindow()==win)want|=64;
    if(lastKeys==want)return;
    lastKeys=want;
    for(int i=0;i<7;i++){
        U bit=1u<<i;
        if((registered&bit) && !(want&bit)){UnregisterHotKey(win,100+i);registered&=~bit;}
        if((want&bit) && !(registered&bit) && RegisterHotKey(win,100+i,0x4000,vk[i]))registered|=bit;
    }
    refresh();
}
static void tick(void){
    unsigned long long now=GetTickCount64();
    if(reader && !alive()){
        disconnect();report("Game closed. Waiting for a new story session.",0);
        if(!IsWindowVisible(win))ShowWindow(win,4);
    }
    if(!reader && now>=nextCheck){connectGame();nextCheck=now+1500;}
    int active=activeApp();keys(active);
    if(work && reader){
        scanTick();
        if(now>=refreshAt){refreshAt=now+200;refresh();}
    }else if(setting<0 && reader && active){
        if(slots[HP].on)apply(HP);
        if(slots[RUN].on)apply(RUN);
    }
}
static LRESULT CALLBACK events(HWND h,UINT msg,WPARAM w,LPARAM l) {
    switch(msg){
        case WM_CREATE:win=h;return 0;
        case WM_ERASEBKGND:return 1;
        case WM_PAINT:paint();return 0;
        case WM_LBUTTONDOWN:handleClick((int)(l&65535)*96/dpi,(int)((l>>16)&65535)*96/dpi);return 0;
        case WM_MOUSEWHEEL:
            if(setting==REP && !work && learn.stage==0){
                int delta=(short)(w>>16)>0?1:-1;
                if(bars+delta>=0&&bars+delta<=89)bars+=delta;
                refresh();
            }return 0;
        case WM_TIMER:tick();return 0;
        case WM_HOTKEY:if(activeApp())action((int)w-100);return 0;
        case WM_DESTROY:
            KillTimer(h,1);keys(0);disconnect();
            DeleteObject(normal);DeleteObject(medium);DeleteObject(bold);DeleteObject(big);DeleteObject(tiny);
            PostQuitMessage(0);return 0;
        default:return DefWindowProcA(h,msg,w,l);
    }
}
static WNDCLASSA windowClass;
static int startupError(int result,const char *stage){
    DWORD code=GetLastError();
    char message[240];
    const char *parts[]={stage,"\r\nWindows error code ",digits(code),
                         "\r\nPlease share this message if you need help."};
    int n=0;
    for(int i=0;i<4;i++)
        for(const char *p=parts[i];*p && n<(int)sizeof(message)-1;p++)message[n++]=*p;
    message[n]=0;
    MessageBoxA(NULL,message,"SR1 Story Menu v2",16);
    return result;
}
static int runUI(void){
    SetProcessDPIAware();
    HDC screen=GetDC(NULL);
    if(screen){dpi=GetDeviceCaps(screen,88);ReleaseDC(NULL,screen);}
    if(dpi<80 || dpi>960)dpi=96;
    int avail=GetSystemMetrics(1)-104;
    if(px(HEIGHT)>avail && avail>=500)dpi=avail*96/HEIGHT;
    HINSTANCE inst=GetModuleHandleA(NULL);
    normal=font(14,400);medium=font(15,600);bold=font(18,650);big=font(27,700);tiny=font(12,700);
    arrow=LoadCursorA(NULL,(const char*)32512);
    windowClass.lpfnWndProc=events;windowClass.hInstance=inst;windowClass.hCursor=arrow;
    windowClass.lpszClassName="SR1StoryMenuLocal";
    if(!RegisterClassA(&windowClass))return startupError(11,"Windows could not register the menu window.");
    RECT rect={0,0,px(WIDTH),px(HEIGHT)};
    DWORD style=0x00CA0000u; /* caption, system menu, minimize */
    DWORD ex=8; /* topmost, for windowed or borderless mode */
    if(!AdjustWindowRectEx(&rect,style,0,ex))return startupError(12,"Windows could not size the menu.");
    win=CreateWindowExA(ex,windowClass.lpszClassName,"Saints Row  |  Story Menu v2",
        style,px(22),px(22),rect.right-rect.left,rect.bottom-rect.top,NULL,NULL,inst,NULL);
    if(!win)return startupError(13,"Windows could not open the menu.");
    ShowWindow(win,5);
    if(!SetTimer(win,1,16,NULL))return startupError(14,"Windows could not start the menu timer.");
    MSG msg;
    int rc;
    while((rc=GetMessageA(&msg,NULL,0,0))>0){TranslateMessage(&msg);DispatchMessageA(&msg);}
    if(rc<0)return startupError(15,"Windows could not read messages for the menu.");
    return 0;
}
#ifdef _WIN32
int WINAPI WinMain(HINSTANCE h,HINSTANCE prev,char *cmd,int mode){(void)h;(void)prev;(void)cmd;(void)mode;return runUI();}
#else
void Entry(void){ExitProcess((UINT)runUI());}
#endif
