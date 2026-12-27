#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <commctrl.h>
#include <dwmapi.h>
#include <cstdlib>
#include <memory>
#include <vector>
#include <string>
#include <filesystem>
#include <algorithm>
#include <chrono>

#include "include/cef_app.h"
#include "include/cef_browser.h"
#include "include/cef_client.h"
#include "include/cef_parser.h"
#include "include/cef_urlrequest.h"
#include "include/cef_sandbox_win.h"
#include "include/cef_version_info.h"
#include "include/cef_command_line.h"
#include "navigation.h"
#include "home_html.h"

namespace {
constexpr COLORREF BG=RGB(255,255,255), PANEL=RGB(245,246,248), LINE=RGB(222,225,230),
    TEXT=RGB(30,33,38), MUTED=RGB(100,105,114), ACCENT=RGB(42,94,180);
enum : int {ID_BACK=101,ID_FORWARD,ID_RELOAD,ID_HOME,ID_GO,ID_ADD,ID_CLOSE,ID_MIN,ID_MAX,ID_EXIT,ID_DEV};
constexpr UINT WM_NEW_TAB=WM_APP+1;
std::string data_page(const std::string& content) {
    return "data:text/html;base64,"+CefBase64Encode(content.data(),content.size()).ToString();
}
const std::string& home_url(){
    static const std::string value=data_page(std::string(reinterpret_cast<const char*>(HOME_HTML),sizeof HOME_HTML));
    return value;
}
std::wstring wide(const std::string& s){return CefString(s).ToWString();}
std::string utf8(const std::wstring& s){return CefString(s).ToString();}
std::string env(const char* name){const char* v=std::getenv(name);return v?std::string(v):std::string();}
std::wstring text_of(HWND hwnd){
    const int n=GetWindowTextLengthW(hwnd);
    std::wstring result(static_cast<size_t>(n)+1,L'\0');
    GetWindowTextW(hwnd,result.data(),n+1);result.resize(n);return result;
}
void fill(HDC dc,RECT r,COLORREF color){HBRUSH b=CreateSolidBrush(color);FillRect(dc,&r,b);DeleteObject(b);}
class Shell;
Shell* shell=nullptr;

class Client final : public CefClient, public CefLifeSpanHandler, public CefDisplayHandler,
                      public CefLoadHandler, public CefKeyboardHandler, public CefDownloadHandler, public CefContextMenuHandler {
public:
    CefRefPtr<CefLifeSpanHandler> GetLifeSpanHandler() override{return this;}
    CefRefPtr<CefDisplayHandler> GetDisplayHandler() override{return this;}
    CefRefPtr<CefLoadHandler> GetLoadHandler() override{return this;}
    CefRefPtr<CefKeyboardHandler> GetKeyboardHandler() override{return this;}
    CefRefPtr<CefDownloadHandler> GetDownloadHandler() override{return this;}
    CefRefPtr<CefContextMenuHandler> GetContextMenuHandler() override{return this;}
    void OnBeforeContextMenu(CefRefPtr<CefBrowser> browser,CefRefPtr<CefFrame>,CefRefPtr<CefContextMenuParams>,CefRefPtr<CefMenuModel> model) override{auto url=browser->GetMainFrame()->GetURL().ToString();if(url.rfind("data:",0)==0){model->Clear();return;}model->AddSeparator();model->AddItem(MENU_ID_USER_FIRST,L"بررسی عنصر (Inspect)");}
    bool OnContextMenuCommand(CefRefPtr<CefBrowser>,CefRefPtr<CefFrame>,CefRefPtr<CefContextMenuParams>,int,EventFlags) override;
    void OnBeforeClose(CefRefPtr<CefBrowser>) override;
    void OnAddressChange(CefRefPtr<CefBrowser>,CefRefPtr<CefFrame>,const CefString&) override;
    void OnTitleChange(CefRefPtr<CefBrowser>,const CefString&) override;
    void OnLoadingStateChange(CefRefPtr<CefBrowser>,bool,bool,bool) override;
    bool OnPreKeyEvent(CefRefPtr<CefBrowser>,const CefKeyEvent&,CefEventHandle,bool*) override;
    bool OnBeforePopup(CefRefPtr<CefBrowser>,CefRefPtr<CefFrame>,int,const CefString&,const CefString&,
        WindowOpenDisposition,bool,const CefPopupFeatures&,CefWindowInfo&,CefRefPtr<CefClient>&,
        CefBrowserSettings&,CefRefPtr<CefDictionaryValue>&,bool*) override;
    bool OnBeforeDownload(CefRefPtr<CefBrowser>,CefRefPtr<CefDownloadItem>,const CefString&,
                          CefRefPtr<CefBeforeDownloadCallback> cb) override {
        cb->Continue(CefString(),true);return true;
    }
private:
    IMPLEMENT_REFCOUNTING(Client);
};

struct Tab {
    CefRefPtr<CefBrowser> browser;
    CefRefPtr<CefURLRequest> request;
    std::wstring title=L"زبانه جدید";
    std::string url;
    unsigned serial=0;
    bool loading=false,closing=false;
};

class SearchRequest final : public CefURLRequestClient {
    int id_; unsigned serial_; std::string query_,origin_,body_;
public:
    SearchRequest(int id,unsigned serial,std::string query,std::string origin):
        id_(id),serial_(serial),query_(std::move(query)),origin_(std::move(origin)){}
    void OnRequestComplete(CefRefPtr<CefURLRequest>) override;
    void OnUploadProgress(CefRefPtr<CefURLRequest>,int64_t,int64_t) override{}
    void OnDownloadProgress(CefRefPtr<CefURLRequest>,int64_t,int64_t) override{}
    void OnDownloadData(CefRefPtr<CefURLRequest> request,const void* bytes,size_t size) override{
        if(size>2*1024*1024-body_.size()){request->Cancel();return;}
        body_.append(static_cast<const char*>(bytes),size);
    }
    bool GetAuthCredentials(bool,const CefString&,int,const CefString&,const CefString&,
                            CefRefPtr<CefAuthCallback>) override{return false;}
private:
    IMPLEMENT_REFCOUNTING(SearchRequest);
};

class Shell {
    HINSTANCE instance_; HWND window_=nullptr, address_=nullptr;
    HWND buttons_[11]{}; HFONT font_=nullptr,tabfont_=nullptr;
    HBRUSH editBrush_=nullptr;
    std::vector<Tab> tabs_; size_t active_=0; bool shutting_=false;
    std::string apiKey_=env("JAURA_GOOGLE_API_KEY"),apiCx_=env("JAURA_GOOGLE_CX");
    bool smoke_=false,smoke_ok_=false;std::string smoke_file_;
    int width_=0,height_=0,dpi_=96;
    int px(int n)const{return MulDiv(n,dpi_,96);}
    int chrome_height()const{return px(91);}
    static constexpr int ids_[11]={ID_BACK,ID_FORWARD,ID_RELOAD,ID_HOME,ID_GO,ID_ADD,ID_CLOSE,ID_MIN,ID_MAX,ID_EXIT};
    RECT tab_rect(size_t i)const{
        int start=px(112),available=std::max(px(70),width_-start-px(278));
        int w=std::min(px(202),available/static_cast<int>(std::max(size_t(1),tabs_.size())));
        return {start+static_cast<int>(i)*w,px(6),start+static_cast<int>(i+1)*w-px(3),px(40)};
    }
    RECT content_rect()const{return {0,chrome_height(),width_,std::max(chrome_height(),height_)};}
    void font(){
        if(font_)DeleteObject(font_);if(tabfont_)DeleteObject(tabfont_);
        font_=CreateFontW(-px(16),0,0,0,FW_BOLD,0,0,0,DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,0,L"Vazirmatn");
        tabfont_=CreateFontW(-px(14),0,0,0,FW_BOLD,0,0,0,DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,0,L"Vazirmatn");
        if(address_)SendMessageW(address_,WM_SETFONT,reinterpret_cast<WPARAM>(font_),TRUE);
    }
    static LRESULT CALLBACK edit_proc(HWND w,UINT m,WPARAM p,LPARAM l,UINT_PTR,DWORD_PTR ref){
        auto* self=reinterpret_cast<Shell*>(ref);
        if(m==WM_KEYDOWN&&p==VK_RETURN){self->go();return 0;}
        if(m==WM_CHAR&&p==VK_RETURN)return 0;
        if(m==WM_KEYDOWN&&self->shortcut(static_cast<int>(p),(GetKeyState(VK_CONTROL)&0x8000)!=0,(GetKeyState(VK_SHIFT)&0x8000)!=0))return 0;
        return DefSubclassProc(w,m,p,l);
    }
    static LRESULT CALLBACK wndproc(HWND w,UINT m,WPARAM p,LPARAM l){
        Shell* self=reinterpret_cast<Shell*>(GetWindowLongPtrW(w,GWLP_USERDATA));
        if(m==WM_NCCREATE){self=static_cast<Shell*>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams);self->window_=w;SetWindowLongPtrW(w,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(self));}
        return self?self->message(m,p,l):DefWindowProcW(w,m,p,l);
    }
    void create_controls(){
        dpi_=static_cast<int>(GetDpiForWindow(window_));if(!dpi_)dpi_=96;
        editBrush_=CreateSolidBrush(PANEL);font();
        address_=CreateWindowExW(0,L"EDIT",L"",WS_CHILD|WS_VISIBLE|WS_TABSTOP|ES_AUTOHSCROLL,
                                0,0,0,0,window_,nullptr,instance_,nullptr);
        SendMessageW(address_,WM_SETFONT,reinterpret_cast<WPARAM>(font_),TRUE);
        SendMessageW(address_,EM_SETLIMITTEXT,8192,0);
        SetWindowSubclass(address_,edit_proc,1,reinterpret_cast<DWORD_PTR>(this));
        const wchar_t* labels[]={L"بازگشت",L"جلو",L"بارگذاری مجدد یا توقف",L"خانه",L"برو",L"زبانه جدید",L"بستن زبانه",L"کوچک کردن",L"بزرگ کردن",L"بستن پنجره",L"ابزار توسعه‌دهنده"};
        for(int i=0;i<11;++i)buttons_[i]=CreateWindowExW(0,L"BUTTON",labels[i],WS_CHILD|WS_VISIBLE|WS_TABSTOP|BS_OWNERDRAW,
                    0,0,0,0,window_,reinterpret_cast<HMENU>(static_cast<INT_PTR>(ids_[i])),instance_,nullptr);
    }
    void layout(){
        RECT rc{};GetClientRect(window_,&rc);width_=rc.right;height_=rc.bottom;
        int y=px(47),h=px(36),x=px(8),w=px(40);
        for(int i=0;i<4;++i){MoveWindow(buttons_[i],x,y,w,h,TRUE);x+=w+px(3);}
        int right=width_-px(8);
        MoveWindow(buttons_[4],right-px(42),y,px(42),h,TRUE);
        MoveWindow(address_,x+px(9),y+px(7),std::max(0,right-px(56)-x),h-px(12),TRUE);
        MoveWindow(buttons_[5],right-px(264),px(5),px(36),px(36),TRUE);
        MoveWindow(buttons_[6],right-px(226),px(5),px(36),px(36),TRUE);
        for(int i=7;i<10;++i)MoveWindow(buttons_[i],width_-px(138)+px(46)*(i-7),0,px(46),px(42),TRUE);
        MoveWindow(buttons_[10],width_-px(184),0,px(46),px(42),TRUE);
        auto r=content_rect();
        for(size_t i=0;i<tabs_.size();++i){
            HWND child=tabs_[i].browser->GetHost()->GetWindowHandle();
            if(child){SetWindowPos(child,HWND_BOTTOM,r.left,r.top,r.right-r.left,r.bottom-r.top,SWP_NOACTIVATE);
                ShowWindow(child,i==active_?SW_SHOW:SW_HIDE);}
        }
        InvalidateRect(window_,nullptr,FALSE);
    }
    void paint(){
        PAINTSTRUCT ps;HDC dc=BeginPaint(window_,&ps);
        RECT bar{0,0,width_,chrome_height()};fill(dc,bar,BG);
        SelectObject(dc,tabfont_);SetBkMode(dc,TRANSPARENT);SetTextColor(dc,ACCENT);
        RECT brand{px(15),px(5),px(108),px(40)};
        DrawTextW(dc,L"◈  JAURA",-1,&brand,DT_SINGLELINE|DT_VCENTER|DT_NOPREFIX);
        for(size_t i=0;i<tabs_.size();++i){
            RECT r=tab_rect(i);fill(dc,r,i==active_?PANEL:BG);
            if(i==active_)fill(dc,{r.left,r.bottom-px(3),r.right,r.bottom},ACCENT);
            r.left+=px(10);r.right-=px(7);SetTextColor(dc,i==active_?TEXT:MUTED);
            const auto& t=tabs_[i];std::wstring title=t.loading?L"· "+t.title:t.title;
            DrawTextW(dc,title.c_str(),-1,&r,DT_SINGLELINE|DT_VCENTER|DT_END_ELLIPSIS|DT_NOPREFIX);
        }
        fill(dc,{px(181),px(47),std::max(px(181),width_-px(52)),px(83)},PANEL);
        fill(dc,{0,chrome_height()-1,width_,chrome_height()},LINE);
        EndPaint(window_,&ps);
    }
    void draw_button(DRAWITEMSTRUCT* d){
        fill(d->hDC,d->rcItem,(d->itemState&ODS_SELECTED)?LINE:PANEL);
        SetBkMode(d->hDC,TRANSPARENT);SelectObject(d->hDC,font_);
        SetTextColor(d->hDC,d->itemState&ODS_DISABLED?MUTED:TEXT);
        const int cx=(d->rcItem.left+d->rcItem.right)/2,cy=(d->rcItem.top+d->rcItem.bottom)/2;
        HPEN pen=CreatePen(PS_SOLID,std::max(1,px(2)),d->itemState&ODS_DISABLED?MUTED:TEXT);
        auto old=SelectObject(d->hDC,pen);auto brush=SelectObject(d->hDC,GetStockObject(NULL_BRUSH));
        auto line=[&](int x,int y,int u,int v){MoveToEx(d->hDC,cx+px(x),cy+px(y),nullptr);LineTo(d->hDC,cx+px(u),cy+px(v));};
        auto cross=[&](){line(-5,-5,5,5);line(-5,5,5,-5);};
        switch(d->CtlID){
        case ID_BACK:line(-7,0,7,0);line(-7,0,-1,-6);line(-7,0,-1,6);break;
        case ID_FORWARD:line(-7,0,7,0);line(7,0,1,-6);line(7,0,1,6);break;
        case ID_RELOAD:if(current()&&current()->loading){cross();break;}Arc(d->hDC,cx-px(7),cy-px(7),cx+px(7),cy+px(7),cx+px(7),cy,cx,cy-px(7));line(0,-7,6,-7);line(6,-7,6,-1);break;
        case ID_HOME:line(-8,0,0,-7);line(0,-7,8,0);line(-5,-2,-5,7);line(-5,7,5,7);line(5,7,5,-2);break;
        case ID_GO:line(-7,0,7,0);line(7,0,1,-6);line(7,0,1,6);break;
        case ID_ADD:line(-6,0,6,0);line(0,-6,0,6);break;
        case ID_CLOSE:case ID_EXIT:cross();break;
        case ID_MIN:line(-6,4,6,4);break;
        case ID_MAX:Rectangle(d->hDC,cx-px(6),cy-px(6),cx+px(6),cy+px(6));break;
        case ID_DEV:line(-3,-5,-8,0);line(-8,0,-3,5);line(3,-5,8,0);line(8,0,3,5);break;
        }
        SelectObject(d->hDC,brush);SelectObject(d->hDC,old);DeleteObject(pen);
        if(d->itemState&ODS_FOCUS){RECT r=d->rcItem;InflateRect(&r,-2,-2);DrawFocusRect(d->hDC,&r);}
    }
    LRESULT message(UINT m,WPARAM p,LPARAM l){
        switch(m){
        case WM_NCCALCSIZE:if(p){if(IsZoomed(window_)){auto* n=reinterpret_cast<NCCALCSIZE_PARAMS*>(l);MONITORINFO mi{sizeof(mi)};if(GetMonitorInfoW(MonitorFromWindow(window_,MONITOR_DEFAULTTONEAREST),&mi))n->rgrc[0]=mi.rcWork;}return 0;}return DefWindowProcW(window_,m,p,l);
        case WM_NCHITTEST:{POINT pt{static_cast<short>(LOWORD(l)),static_cast<short>(HIWORD(l))};ScreenToClient(window_,&pt);for(HWND button:buttons_){if(!button)continue;RECT br{};GetWindowRect(button,&br);MapWindowPoints(nullptr,window_,reinterpret_cast<POINT*>(&br),2);if(PtInRect(&br,pt))return HTCLIENT;}int e=px(7);if(!IsZoomed(window_)){bool left=pt.x<e,right=pt.x>=width_-e,top=pt.y<e,bottom=pt.y>=height_-e;if(top)return left?HTTOPLEFT:right?HTTOPRIGHT:HTTOP;if(bottom)return left?HTBOTTOMLEFT:right?HTBOTTOMRIGHT:HTBOTTOM;if(left)return HTLEFT;if(right)return HTRIGHT;}if(pt.y<px(42)&&pt.x<width_-px(278)){for(size_t i=0;i<tabs_.size();++i){RECT r=tab_rect(i);if(PtInRect(&r,pt))return HTCLIENT;}return HTCAPTION;}return HTCLIENT;}
        case WM_CREATE:create_controls();return 0;
        case WM_SIZE:if(address_)layout();return 0;
        case WM_DPICHANGED:{dpi_=HIWORD(p);font();auto* r=reinterpret_cast<RECT*>(l);SetWindowPos(window_,nullptr,r->left,r->top,r->right-r->left,r->bottom-r->top,SWP_NOZORDER|SWP_NOACTIVATE);return 0;}
        case WM_ERASEBKGND:return 1;
        case WM_PAINT:paint();return 0;
        case WM_CTLCOLOREDIT:{HDC dc=reinterpret_cast<HDC>(p);SetTextColor(dc,TEXT);SetBkColor(dc,PANEL);return reinterpret_cast<LRESULT>(editBrush_);}
        case WM_DRAWITEM:draw_button(reinterpret_cast<DRAWITEMSTRUCT*>(l));return TRUE;
        case WM_COMMAND:if(HIWORD(p)==BN_CLICKED){
            switch(LOWORD(p)){case ID_BACK:if(auto* t=current())t->browser->GoBack();break;
            case ID_FORWARD:if(auto* t=current())t->browser->GoForward();break;
            case ID_RELOAD:reload();break;case ID_HOME:home();break;case ID_GO:go();break;
            case ID_ADD:add(home_url());break;case ID_CLOSE:close_current();break;case ID_MIN:ShowWindow(window_,SW_MINIMIZE);break;case ID_MAX:ShowWindow(window_,IsZoomed(window_)?SW_RESTORE:SW_MAXIMIZE);break;case ID_EXIT:PostMessageW(window_,WM_CLOSE,0,0);break;case ID_DEV:devtools();break;}
        }return 0;
        case WM_LBUTTONDOWN:{POINT pt{static_cast<short>(LOWORD(l)),static_cast<short>(HIWORD(l))};
            for(size_t i=0;i<tabs_.size();++i){RECT r=tab_rect(i);if(PtInRect(&r,pt)){activate(i);break;}}return 0;}
        case WM_NEW_TAB:{std::unique_ptr<std::string> url(reinterpret_cast<std::string*>(l));if(!shutting_)add(*url);return 0;}
        case WM_TIMER:
            if(p==1&&smoke_){KillTimer(window_,1);shutdown();}return 0;
        case WM_CLOSE:shutdown();return 0;
        case WM_DESTROY:CefQuitMessageLoop();return 0;
        default:return DefWindowProcW(window_,m,p,l);
        }
    }
public:
    Shell(HINSTANCE inst,bool smoke,std::string smoke_file):instance_(inst),smoke_(smoke),smoke_file_(std::move(smoke_file)){}
    ~Shell(){if(font_)DeleteObject(font_);if(tabfont_)DeleteObject(tabfont_);if(editBrush_)DeleteObject(editBrush_);}
    bool init(){
        wchar_t exe[32768]{}; GetModuleFileNameW(nullptr,exe,32768);
        auto fontPath=std::filesystem::path(exe).parent_path()/L"Vazirmatn-Bold.ttf";
        AddFontResourceExW(fontPath.c_str(),FR_PRIVATE,nullptr);
        INITCOMMONCONTROLSEX c{sizeof(c),ICC_STANDARD_CLASSES};InitCommonControlsEx(&c);
        WNDCLASSEXW wc{};wc.cbSize=sizeof(wc);wc.lpfnWndProc=wndproc;wc.hInstance=instance_;
        wc.hCursor=LoadCursorW(nullptr,IDC_ARROW);wc.hIcon=LoadIconW(nullptr,IDI_APPLICATION);wc.lpszClassName=L"Jaura.Window";
        if(!RegisterClassExW(&wc))return false;
        window_=CreateWindowExW(0,wc.lpszClassName,L"Jaura",WS_OVERLAPPEDWINDOW|WS_CLIPCHILDREN,
                               CW_USEDEFAULT,CW_USEDEFAULT,1220,820,nullptr,nullptr,instance_,this);
        if(!window_)return false;
        BOOL dark=FALSE;DwmSetWindowAttribute(window_,20,&dark,sizeof(dark));
        ShowWindow(window_,SW_SHOW);UpdateWindow(window_);
        auto initial=std::make_unique<std::string>(smoke_?data_page("<title>Jaura smoke</title><h1>CEF works</h1>"):home_url());
        if(!PostMessageW(window_,WM_NEW_TAB,0,reinterpret_cast<LPARAM>(initial.get())))return false;initial.release();
        if(smoke_)SetTimer(window_,1,5000,nullptr);
        return true;
    }
    HWND hwnd()const{return window_;}
    Tab* current(){return active_<tabs_.size()?&tabs_[active_]:nullptr;}
    Tab* find(int id){for(auto& t:tabs_)if(t.browser->GetIdentifier()==id)return &t;return nullptr;}
    void sync(){
        auto* t=current();if(!t)return;
        
        EnableWindow(buttons_[0],t->browser->CanGoBack());EnableWindow(buttons_[1],t->browser->CanGoForward());
        InvalidateRect(buttons_[2],nullptr,TRUE);
        std::wstring title=t->title+L" — Jaura";SetWindowTextW(window_,title.c_str());
        InvalidateRect(window_,nullptr,FALSE);
    }
    bool add(const std::string& url){
        if(shutting_||!jau_fn_open_tab_allowed(static_cast<intptr_t>(tabs_.size()),sizeof(void*))){
            if(!shutting_)MessageBeep(MB_ICONWARNING);return false;}
        auto r=content_rect();CefWindowInfo info;info.SetAsChild(window_,CefRect(r.left,r.top,r.right-r.left,r.bottom-r.top));
        info.runtime_style=CEF_RUNTIME_STYLE_ALLOY;
        CefBrowserSettings settings;CefRefPtr<Client> client(new Client);
        auto browser=CefBrowserHost::CreateBrowserSync(info,client,url,settings,nullptr,nullptr);
        if(!browser)return false;
        Tab tab;tab.browser=browser;tab.url=url;tabs_.push_back(std::move(tab));activate(tabs_.size()-1);return true;
    }
    void activate(size_t i){if(i>=tabs_.size())return;active_=i;layout();if(auto* t=current()){SetWindowTextW(address_,t->url.rfind("data:",0)==0?L"":wide(t->url).c_str());t->browser->GetHost()->SetFocus(true);}sync();}
    void focus_address(){SetFocus(address_);SendMessageW(address_,EM_SETSEL,0,-1);}
    static bool internal(CefRefPtr<CefBrowser> browser){auto url=browser->GetMainFrame()->GetURL().ToString();return url.rfind("data:",0)==0||url.rfind("chrome:",0)==0||url.rfind("devtools:",0)==0;}
    static void dev_window(CefWindowInfo& info,HWND parent){RECT r{};GetWindowRect(parent,&r);int width=std::min(780L,std::max(400L,(r.right-r.left)/2));info.SetAsPopup(parent,L"Jaura Developer Tools");info.bounds=CefRect(r.right-width,r.top+48,width,std::max(300L,r.bottom-r.top-48));info.runtime_style=CEF_RUNTIME_STYLE_ALLOY;}
    void devtools(bool inspect=false,CefPoint point=CefPoint()){
        auto* t=current();if(!t||t->closing||internal(t->browser))return;
        auto host=t->browser->GetHost();
        if(host->HasDevTools()&&!inspect){host->CloseDevTools();return;}
        CefWindowInfo info;dev_window(info,window_);
        CefBrowserSettings settings;host->ShowDevTools(info,nullptr,settings,point);
    }
    bool shortcut(int key,bool ctrl,bool shift){
        if(key==VK_F12||(ctrl&&shift&&(key=='I'||key=='J'||key=='C'))){devtools();return true;}
        if(!ctrl)return false;
        switch(key){case 'L':focus_address();return true;case 'T':add(home_url());focus_address();return true;
        case 'W':close_current();return true;case 'R':reload();return true;
        case VK_TAB:activate(static_cast<size_t>(jau_fn_next_tab(active_,tabs_.size(),shift)));return true;default:return false;}
    }
    void cancel(Tab& t){++t.serial;if(t.request){auto req=t.request;t.request=nullptr;req->Cancel();}}
    void load(Tab& t,const std::string& url){
        cancel(t);t.browser->GetMainFrame()->LoadURL(url);t.browser->GetHost()->SetFocus(true);
    }
    void go(){
        auto* t=current();if(!t||t->closing)return;
        auto dest=jaura::resolve(utf8(text_of(address_)));
        switch(dest.kind){
        case jaura::Destination::Empty:home();break;
        case jaura::Destination::Web:load(*t,dest.value);break;
        case jaura::Destination::Search:search(*t,dest.value);break;
        default:MessageBeep(MB_ICONWARNING);break;
        }
    }
    void home(){if(auto* t=current())load(*t,home_url());}
    void reload(){if(auto* t=current()){cancel(*t);if(t->loading)t->browser->StopLoad();else t->browser->Reload();}}
    void search(Tab& t,const std::string& query){
        if(apiKey_.empty()||apiCx_.empty()){load(t,jaura::google(query));return;}
        cancel(t);
        auto r=CefRequest::Create();
        r->SetURL("https://customsearch.googleapis.com/customsearch/v1?cx="+jaura::encode(apiCx_)+"&q="+jaura::encode(query));
        r->SetMethod("GET");r->SetHeaderByName("X-Goog-Api-Key",apiKey_,true);
        r->SetFlags(UR_FLAG_SKIP_CACHE|UR_FLAG_STOP_ON_REDIRECT);
        CefRefPtr<SearchRequest> client(new SearchRequest(t.browser->GetIdentifier(),t.serial,query,t.browser->GetMainFrame()->GetURL().ToString()));
        t.request=CefURLRequest::Create(r,client,nullptr);
        if(!t.request)load(t,jaura::google(query));
    }
    void search_complete(int id,unsigned serial,const std::string& origin,const std::string& query,const std::string& body,bool ok){
        Tab* t=find(id);if(!t||t->closing||t->serial!=serial)return;
        t->request=nullptr;if(t->browser->GetMainFrame()->GetURL().ToString()!=origin)return;
        if(!ok){load(*t,jaura::google(query));return;}
        auto value=CefParseJSON(body,JSON_PARSER_RFC);
        if(!value||value->GetType()!=VTYPE_DICTIONARY){load(*t,jaura::google(query));return;}
        auto dict=value->GetDictionary();
        if(dict->HasKey("error")){load(*t,jaura::google(query));return;}
        auto items=dict->GetList("items");
        std::string page="<!doctype html><html lang=fa dir=rtl><meta charset=utf-8><meta name=viewport content='width=device-width'><meta http-equiv='Content-Security-Policy' content=\"default-src 'none'; style-src 'unsafe-inline'; base-uri 'none'\"><title>جست‌وجوی ژائورا</title><style>body{background:#ffffff;color:#202124;font:16px Segoe UI,sans-serif;max-width:760px;margin:60px auto;padding:20px}a{color:#2459b4}article{padding:18px 0;border-bottom:1px solid #e1e4e8}p{color:#62676e;line-height:1.55}</style><h1>نتایج جست‌وجو</h1><p>"+jaura::html(query)+" · Google Programmable Search</p>";
        size_t count=0;if(items)for(size_t i=0;i<items->GetSize()&&i<10;++i){
            auto item=items->GetDictionary(i);if(!item)continue;auto link=item->GetString("link").ToString();
            if(!jaura::web_url(link))continue;
            page+="<article><a href=\""+jaura::html(link)+"\">"+jaura::html(item->GetString("title").ToString())+"</a><p>"+jaura::html(item->GetString("snippet").ToString())+"</p></article>";++count;
        }
        if(!count)page+="<p>نتیجه‌ای یافت نشد.</p>";
        page+="<p><a href=\""+jaura::html(jaura::google(query))+"\">ادامه در گوگل</a></p>";
        load(*t,data_page(page));
    }
    void close_current(){if(auto* t=current()){if(t->closing)return;cancel(*t);t->browser->GetHost()->CloseBrowser(false);}}
    void closed(int id){
        auto it=std::find_if(tabs_.begin(),tabs_.end(),[&](const Tab& t){return t.browser->GetIdentifier()==id;});
        if(it==tabs_.end())return;
        size_t index=static_cast<size_t>(it-tabs_.begin());cancel(*it);tabs_.erase(it);
        if(tabs_.empty()){DestroyWindow(window_);return;}
        if(index<active_)--active_;else if(index==active_)active_=static_cast<size_t>(jau_fn_tab_after_close(index,tabs_.size()));
        if(!shutting_){layout();sync();}
    }
    void shutdown(){
        if(shutting_)return;shutting_=true;
        if(tabs_.empty()){DestroyWindow(window_);return;}
        std::vector<CefRefPtr<CefBrowser>> list;
        for(auto& t:tabs_){t.closing=true;cancel(t);list.push_back(t.browser);}
        for(auto& b:list)b->GetHost()->CloseBrowser(true);
    }
    void address(int id,const std::string& value){if(auto* t=find(id)){t->url=value;if(internal(t->browser)&&t->browser->GetHost()->HasDevTools())t->browser->GetHost()->CloseDevTools();if(t==current()){if(GetFocus()!=address_)SetWindowTextW(address_,value.rfind("data:",0)==0?L"":wide(value).c_str());sync();}}}
    void title(int id,const std::wstring& title){
        if(auto* t=find(id)){t->title=title.empty()?L"زبانه جدید":title.substr(0,200);sync();
            if(smoke_&&!smoke_ok_&&title==L"Jaura smoke"){
                smoke_ok_=true;HANDLE f=CreateFileW(wide(smoke_file_).c_str(),GENERIC_WRITE,0,nullptr,CREATE_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);
                if(f!=INVALID_HANDLE_VALUE){const char msg[]="CEF rendered a page\n";DWORD n;WriteFile(f,msg,sizeof(msg)-1,&n,nullptr);CloseHandle(f);}
                PostMessageW(window_,WM_CLOSE,0,0);
            }
        }
    }
    void loading(int id,bool value){if(auto* t=find(id)){t->loading=value;sync();}}
};
bool Client::OnContextMenuCommand(CefRefPtr<CefBrowser> browser,CefRefPtr<CefFrame>,CefRefPtr<CefContextMenuParams> params,int command,EventFlags){
    if(command!=MENU_ID_USER_FIRST)return false;
    if(!shell||Shell::internal(browser))return true;
    CefWindowInfo info;Shell::dev_window(info,shell->hwnd());
    CefBrowserSettings settings;browser->GetHost()->ShowDevTools(info,nullptr,settings,CefPoint(params->GetXCoord(),params->GetYCoord()));return true;
}
void Client::OnBeforeClose(CefRefPtr<CefBrowser> b){if(shell)shell->closed(b->GetIdentifier());}
void Client::OnAddressChange(CefRefPtr<CefBrowser> b,CefRefPtr<CefFrame> f,const CefString& url){if(shell&&f->IsMain())shell->address(b->GetIdentifier(),url.ToString());}
void Client::OnTitleChange(CefRefPtr<CefBrowser> b,const CefString& title){if(shell)shell->title(b->GetIdentifier(),title.ToWString());}
void Client::OnLoadingStateChange(CefRefPtr<CefBrowser> b,bool loading,bool,bool){if(shell)shell->loading(b->GetIdentifier(),loading);}
bool Client::OnPreKeyEvent(CefRefPtr<CefBrowser>,const CefKeyEvent& e,CefEventHandle,bool*){
    return shell&&e.type==KEYEVENT_RAWKEYDOWN&&shell->shortcut(e.windows_key_code,(e.modifiers&EVENTFLAG_CONTROL_DOWN)!=0,(e.modifiers&EVENTFLAG_SHIFT_DOWN)!=0);
}
bool Client::OnBeforePopup(CefRefPtr<CefBrowser>,CefRefPtr<CefFrame>,int,const CefString& url,const CefString&,WindowOpenDisposition,bool gesture,const CefPopupFeatures&,CefWindowInfo&,CefRefPtr<CefClient>&,CefBrowserSettings&,CefRefPtr<CefDictionaryValue>&,bool*){
    if(shell&&gesture&&jaura::web_url(url.ToString())){
        auto copy=std::make_unique<std::string>(url.ToString());if(PostMessageW(shell->hwnd(),WM_NEW_TAB,0,reinterpret_cast<LPARAM>(copy.get())))copy.release();
    }
    return true;
}
void SearchRequest::OnRequestComplete(CefRefPtr<CefURLRequest> request){
    auto response=request->GetResponse();
    if(shell)shell->search_complete(id_,serial_,origin_,query_,body_,request->GetRequestStatus()==UR_SUCCESS&&response&&response->GetStatus()==200);
}

class App final:public CefApp,public CefBrowserProcessHandler {
    HINSTANCE instance_;bool smoke_;std::string smoke_file_;std::unique_ptr<Shell> owned_;
public:
    App(HINSTANCE i,bool smoke,std::string file):instance_(i),smoke_(smoke),smoke_file_(std::move(file)){}
    CefRefPtr<CefBrowserProcessHandler> GetBrowserProcessHandler() override{return this;}
    void OnBeforeCommandLineProcessing(const CefString& process_type,CefRefPtr<CefCommandLine> command_line) override{
        if(process_type.empty()){command_line->AppendSwitch("disable-background-networking");command_line->AppendSwitch("disable-component-update");}
        if(smoke_ && process_type.empty()){command_line->AppendSwitch("disable-gpu");command_line->AppendSwitch("disable-gpu-compositing");}
    }
    void OnContextInitialized() override{
        owned_=std::make_unique<Shell>(instance_,smoke_,smoke_file_);shell=owned_.get();
        if(!owned_->init()){if(!smoke_)MessageBoxW(nullptr,L"ساخت پنجره مرورگر ناموفق بود.",L"Jaura",MB_ICONERROR);CefQuitMessageLoop();}
    }
    void release(){shell=nullptr;owned_.reset();}
private:IMPLEMENT_REFCOUNTING(App);
};
}

CEF_BOOTSTRAP_EXPORT int RunWinMain(HINSTANCE instance,LPWSTR,int,void* sandbox_info,cef_version_info_t*) {
    CefMainArgs args(instance);
    int code=CefExecuteProcess(args,nullptr,sandbox_info);if(code>=0)return code;
    if(!sandbox_info){if(!wcsstr(GetCommandLineW(),L"--jaura-smoke"))MessageBoxW(nullptr,L"مرورگر را از پوشه نصب اجرا کنید؛ محیط امن CEF ضروری است.",L"Jaura",MB_ICONERROR);return 2;}
    auto cmd=CefCommandLine::CreateCommandLine();cmd->InitFromString(GetCommandLineW());
    if(cmd->HasSwitch("no-sandbox")||cmd->HasSwitch("disable-web-security"))return 2;
    bool smoke=cmd->HasSwitch("jaura-smoke");auto marker=cmd->GetSwitchValue("jaura-smoke").ToString();
    CefSettings settings;settings.no_sandbox=false;
    settings.command_line_args_disabled=true;
    settings.persist_session_cookies=true;
    settings.log_severity=smoke?LOGSEVERITY_INFO:LOGSEVERITY_WARNING;
    CefString(&settings.locale)="fa";
    if(smoke)CefString(&settings.log_file)=wide(marker+".log");
    auto local=env("LOCALAPPDATA");if(local.empty())return 3;
    auto profile=std::filesystem::path(wide(local))/L"Jaura"/(smoke?(L"SmokeProfile-"+std::to_wstring(GetCurrentProcessId())):L"Profile");
    std::error_code ec;std::filesystem::create_directories(profile,ec);if(ec)return 3;
    CefString(&settings.root_cache_path)=profile.wstring();
    CefString(&settings.cache_path)=profile.wstring();
    CefRefPtr<App> app(new App(instance,smoke,marker));
    if(!CefInitialize(args,settings,app,sandbox_info))return CefGetExitCode();
    CefRunMessageLoop();app->release();CefShutdown();return 0;
}
