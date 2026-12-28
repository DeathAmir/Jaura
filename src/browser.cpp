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
#include <functional>
#include <unordered_set>
#include <ctime>
#include <shellapi.h>
#include <shobjidl.h>

#include "include/cef_app.h"
#include "include/cef_browser.h"
#include "include/cef_client.h"
#include "include/cef_parser.h"
#include "include/cef_urlrequest.h"
#include "include/cef_sandbox_win.h"
#include "include/cef_version_info.h"
#include "include/cef_command_line.h"
#include "include/cef_permission_handler.h"
#include "include/cef_request_handler.h"
#include "include/cef_ssl_status.h"
#include "include/cef_ssl_info.h"
#include "navigation.h"
#include "security.h"
#include "home_html.h"

namespace {
constexpr COLORREF BG=RGB(255,255,255), PANEL=RGB(245,246,248), LINE=RGB(222,225,230),
    TEXT=RGB(30,33,38), MUTED=RGB(100,105,114), ACCENT=RGB(42,94,180);
enum : int {ID_BACK=101,ID_FORWARD,ID_RELOAD,ID_HOME,ID_GO,ID_ADD,ID_CLOSE,ID_MIN,ID_MAX,ID_EXIT,ID_DEV,ID_SECURITY};
constexpr UINT WM_NEW_TAB=WM_APP+1, WM_ACTION=WM_APP+2;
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
                      public CefLoadHandler, public CefKeyboardHandler, public CefDownloadHandler, public CefContextMenuHandler,
                      public CefRequestHandler, public CefPermissionHandler {
public:
    CefRefPtr<CefLifeSpanHandler> GetLifeSpanHandler() override{return this;}
    CefRefPtr<CefDisplayHandler> GetDisplayHandler() override{return this;}
    CefRefPtr<CefLoadHandler> GetLoadHandler() override{return this;}
    CefRefPtr<CefKeyboardHandler> GetKeyboardHandler() override{return this;}
    CefRefPtr<CefDownloadHandler> GetDownloadHandler() override{return this;}
    CefRefPtr<CefContextMenuHandler> GetContextMenuHandler() override{return this;}
    void OnBeforeContextMenu(CefRefPtr<CefBrowser> browser,CefRefPtr<CefFrame>,CefRefPtr<CefContextMenuParams>,CefRefPtr<CefMenuModel> model) override{auto url=browser->GetMainFrame()->GetURL().ToString();if(url.rfind("data:",0)==0){model->Clear();return;}model->AddSeparator();model->AddItem(MENU_ID_USER_FIRST,L"بررسی عنصر (Inspect)");}
    bool OnContextMenuCommand(CefRefPtr<CefBrowser>,CefRefPtr<CefFrame>,CefRefPtr<CefContextMenuParams>,int,EventFlags) override;
    CefRefPtr<CefRequestHandler> GetRequestHandler() override{return this;}
    CefRefPtr<CefPermissionHandler> GetPermissionHandler() override{return this;}
    bool OnBeforeBrowse(CefRefPtr<CefBrowser>,CefRefPtr<CefFrame>,CefRefPtr<CefRequest>,bool,bool) override;
    bool OnCertificateError(CefRefPtr<CefBrowser>,cef_errorcode_t,const CefString&,CefRefPtr<CefSSLInfo>,CefRefPtr<CefCallback>) override;
    void OnLoadError(CefRefPtr<CefBrowser>,CefRefPtr<CefFrame>,ErrorCode,const CefString&,const CefString&) override;
    bool OnRequestMediaAccessPermission(CefRefPtr<CefBrowser>,CefRefPtr<CefFrame>,const CefString&,uint32_t,CefRefPtr<CefMediaAccessCallback>) override;
    bool OnShowPermissionPrompt(CefRefPtr<CefBrowser>,uint64_t,const CefString&,uint32_t,CefRefPtr<CefPermissionPromptCallback>) override;
    void OnDismissPermissionPrompt(CefRefPtr<CefBrowser>,uint64_t,cef_permission_request_result_t) override;
    void OnBeforeClose(CefRefPtr<CefBrowser>) override;
    void OnAddressChange(CefRefPtr<CefBrowser>,CefRefPtr<CefFrame>,const CefString&) override;
    void OnTitleChange(CefRefPtr<CefBrowser>,const CefString&) override;
    void OnLoadingStateChange(CefRefPtr<CefBrowser>,bool,bool,bool) override;
    bool OnPreKeyEvent(CefRefPtr<CefBrowser>,const CefKeyEvent&,CefEventHandle,bool*) override;
    bool OnBeforePopup(CefRefPtr<CefBrowser>,CefRefPtr<CefFrame>,int,const CefString&,const CefString&,
        cef_window_open_disposition_t,bool,const CefPopupFeatures&,CefWindowInfo&,CefRefPtr<CefClient>&,
        CefBrowserSettings&,CefRefPtr<CefDictionaryValue>&,bool*) override;
    bool OnBeforeDownload(CefRefPtr<CefBrowser>,CefRefPtr<CefDownloadItem>,const CefString&,
                          CefRefPtr<CefBeforeDownloadCallback> cb) override {
        cb->Continue(CefString(),true);return true;
    }
private:
    std::unordered_set<uint64_t> pending_prompts_;
    IMPLEMENT_REFCOUNTING(Client);
};

struct Tab {
    CefRefPtr<CefBrowser> browser;
    CefRefPtr<CefURLRequest> request;
    std::wstring title=L"زبانه جدید";
    std::string url;
    unsigned serial=0;
    bool loading=false,closing=false;
    std::string pending_url,failed_url,error_page,search_page;
    int cert_error=0,net_error=0;
    unsigned navigation=0;
    CefRefPtr<CefX509Certificate> failed_cert;
    jaura::Trust trust=jaura::Trust::Internal;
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
    HINSTANCE instance_; HWND window_=nullptr, address_=nullptr, content_=nullptr;
    HWND buttons_[12]{}; HFONT font_=nullptr,tabfont_=nullptr;
    HBRUSH editBrush_=nullptr;
    std::vector<Tab> tabs_; size_t active_=0; bool shutting_=false;
    std::string apiKey_=env("JAURA_GOOGLE_API_KEY"),apiCx_=env("JAURA_GOOGLE_CX");
    bool permission_open_=false;
    bool smoke_=false,smoke_ok_=false;std::string smoke_file_;
    int width_=0,height_=0,dpi_=96;
    int px(int n)const{return MulDiv(n,dpi_,96);}
    int chrome_height()const{return px(91);}
    static constexpr int ids_[12]={ID_BACK,ID_FORWARD,ID_RELOAD,ID_HOME,ID_GO,ID_ADD,ID_CLOSE,ID_MIN,ID_MAX,ID_EXIT,ID_DEV,ID_SECURITY};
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
        if(m==WM_GETDLGCODE)return DefSubclassProc(w,m,p,l)|DLGC_WANTALLKEYS;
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
        // Keep Chromium in a clipped child viewport. It must never cover the native chrome.
        content_=CreateWindowExW(0,L"STATIC",L"",WS_CHILD|WS_VISIBLE|WS_CLIPCHILDREN|WS_CLIPSIBLINGS,
                                0,0,0,0,window_,nullptr,instance_,nullptr);
        address_=CreateWindowExW(0,L"EDIT",L"",WS_CHILD|WS_VISIBLE|WS_CLIPSIBLINGS|WS_TABSTOP|ES_AUTOHSCROLL,
                                0,0,0,0,window_,nullptr,instance_,nullptr);
        SendMessageW(address_,WM_SETFONT,reinterpret_cast<WPARAM>(font_),TRUE);
        SendMessageW(address_,EM_SETLIMITTEXT,8192,0);
        SetWindowSubclass(address_,edit_proc,1,reinterpret_cast<DWORD_PTR>(this));
        const wchar_t* labels[]={L"بازگشت",L"جلو",L"بارگذاری مجدد یا توقف",L"خانه",L"برو",L"زبانه جدید",L"بستن زبانه",L"کوچک کردن",L"بزرگ کردن",L"بستن پنجره",L"ابزار توسعه‌دهنده",L"اطلاعات امنیت سایت"};
        for(int i=0;i<12;++i)buttons_[i]=CreateWindowExW(0,L"BUTTON",labels[i],WS_CHILD|WS_VISIBLE|WS_CLIPSIBLINGS|WS_TABSTOP|BS_OWNERDRAW,
                    0,0,0,0,window_,reinterpret_cast<HMENU>(static_cast<INT_PTR>(ids_[i])),instance_,nullptr);
    }
    void layout(){
        RECT rc{};GetClientRect(window_,&rc);width_=rc.right;height_=rc.bottom;
        int y=px(47),h=px(36),x=px(8),w=px(40);
        for(int i=0;i<4;++i){MoveWindow(buttons_[i],x,y,w,h,TRUE);x+=w+px(3);}
        int right=width_-px(8);
        MoveWindow(buttons_[4],right-px(42),y,px(42),h,TRUE);
        MoveWindow(buttons_[11],x+px(2),y,px(36),h,TRUE);
        MoveWindow(address_,x+px(43),y+px(7),std::max(0,right-px(90)-x),h-px(12),TRUE);
        MoveWindow(buttons_[5],right-px(264),px(5),px(36),px(36),TRUE);
        MoveWindow(buttons_[6],right-px(226),px(5),px(36),px(36),TRUE);
        for(int i=7;i<10;++i)MoveWindow(buttons_[i],width_-px(138)+px(46)*(i-7),0,px(46),px(42),TRUE);
        MoveWindow(buttons_[10],width_-px(184),0,px(46),px(42),TRUE);
        auto r=content_rect();
        SetWindowPos(content_,HWND_BOTTOM,r.left,r.top,std::max(0L,r.right-r.left),std::max(0L,r.bottom-r.top),SWP_NOACTIVATE);
        for(size_t i=0;i<tabs_.size();++i){
            HWND child=tabs_[i].browser->GetHost()->GetWindowHandle();
            if(child){SetWindowPos(child,nullptr,0,0,std::max(0L,r.right-r.left),std::max(0L,r.bottom-r.top),SWP_NOACTIVATE|SWP_NOZORDER);
                ShowWindow(child,i==active_?SW_SHOWNA:SW_HIDE);}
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
        auto trust=current()?current()->trust:jaura::Trust::Internal;
        COLORREF ink=d->itemState&ODS_DISABLED?MUTED:TEXT;
        if(d->CtlID==ID_SECURITY)ink=trust==jaura::Trust::Secure?RGB(18,122,71):
            (trust==jaura::Trust::Invalid||trust==jaura::Trust::Insecure||trust==jaura::Trust::Mixed?RGB(185,58,43):MUTED);
        HPEN pen=CreatePen(PS_SOLID,std::max(1,px(2)),ink);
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
        case ID_SECURITY:{
            if(trust==jaura::Trust::Secure){
                POINT shield[]={{cx,cy-px(9)},{cx+px(8),cy-px(5)},{cx+px(7),cy+px(3)},{cx,cy+px(9)},{cx-px(7),cy+px(3)},{cx-px(8),cy-px(5)},{cx,cy-px(9)}};
                Polyline(d->hDC,shield,7);line(-4,0,-1,3);line(-1,3,4,-3);
            }else if(trust==jaura::Trust::Invalid||trust==jaura::Trust::Insecure||trust==jaura::Trust::Mixed){
                line(0,-8,-9,7);line(-9,7,9,7);line(9,7,0,-8);line(0,-3,0,2);line(0,4,0,5);
            }else {Ellipse(d->hDC,cx-px(8),cy-px(8),cx+px(8),cy+px(8));line(0,-4,0,-3);line(0,-1,0,4);}
            break;}
        case ID_DEV:line(-3,-5,-8,0);line(-8,0,-3,5);line(3,-5,8,0);line(8,0,3,5);break;
        }
        SelectObject(d->hDC,brush);SelectObject(d->hDC,old);DeleteObject(pen);
        if(d->itemState&ODS_FOCUS){RECT r=d->rcItem;InflateRect(&r,-2,-2);DrawFocusRect(d->hDC,&r);}
    }
    LRESULT message(UINT m,WPARAM p,LPARAM l){
        switch(m){
        case WM_NCCALCSIZE:if(p){if(IsZoomed(window_)){auto* n=reinterpret_cast<NCCALCSIZE_PARAMS*>(l);MONITORINFO mi{sizeof(mi)};if(GetMonitorInfoW(MonitorFromWindow(window_,MONITOR_DEFAULTTONEAREST),&mi))n->rgrc[0]=mi.rcWork;}return 0;}return DefWindowProcW(window_,m,p,l);
        case WM_NCHITTEST:{POINT pt{static_cast<short>(LOWORD(l)),static_cast<short>(HIWORD(l))};ScreenToClient(window_,&pt);for(HWND button:buttons_){if(!button)continue;RECT br{};GetWindowRect(button,&br);MapWindowPoints(nullptr,window_,reinterpret_cast<POINT*>(&br),2);if(PtInRect(&br,pt))return HTCLIENT;}int e=px(7);if(!IsZoomed(window_)){bool left=pt.x<e,right=pt.x>=width_-e,top=pt.y<e,bottom=pt.y>=height_-e;if(top)return left?HTTOPLEFT:right?HTTOPRIGHT:HTTOP;if(bottom)return left?HTBOTTOMLEFT:right?HTBOTTOMRIGHT:HTBOTTOM;if(left)return HTLEFT;if(right)return HTRIGHT;}if(pt.y<px(42)&&pt.x<width_-px(278)){for(size_t i=0;i<tabs_.size();++i){RECT r=tab_rect(i);if(PtInRect(&r,pt))return HTCLIENT;}return HTCAPTION;}return HTCLIENT;}
        case WM_CREATE:create_controls();return content_&&address_?0:-1;
        case WM_GETMINMAXINFO:{auto* mm=reinterpret_cast<MINMAXINFO*>(l);mm->ptMinTrackSize={px(560),px(300)};return 0;}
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
            case ID_ADD:if(add(home_url()))focus_address();break;case ID_CLOSE:close_current();break;case ID_MIN:ShowWindow(window_,SW_MINIMIZE);break;case ID_MAX:ShowWindow(window_,IsZoomed(window_)?SW_RESTORE:SW_MAXIMIZE);break;case ID_EXIT:PostMessageW(window_,WM_CLOSE,0,0);break;case ID_DEV:devtools();break;case ID_SECURITY:site_info();break;}
        }return 0;
        case WM_LBUTTONDOWN:{POINT pt{static_cast<short>(LOWORD(l)),static_cast<short>(HIWORD(l))};
            for(size_t i=0;i<tabs_.size();++i){RECT r=tab_rect(i);if(PtInRect(&r,pt)){activate(i);break;}}return 0;}
        case WM_ACTION:{std::unique_ptr<std::function<void()>> action(reinterpret_cast<std::function<void()>*>(l));(*action)();return 0;}
        case WM_NEW_TAB:{std::unique_ptr<std::string> url(reinterpret_cast<std::string*>(l));if(!shutting_)add(*url);return 0;}
        case WM_TIMER:
            if(p==1&&smoke_){KillTimer(window_,1);shutdown();}else if(p==2){if(auto* t=current())refresh_security(*t);}return 0;
        case WM_CLOSE:shutdown();return 0;
        case WM_DESTROY:{KillTimer(window_,2);
            MSG queued{};while(PeekMessageW(&queued,window_,WM_ACTION,WM_ACTION,PM_REMOVE))
                delete reinterpret_cast<std::function<void()>*>(queued.lParam);
            while(PeekMessageW(&queued,window_,WM_NEW_TAB,WM_NEW_TAB,PM_REMOVE))
                delete reinterpret_cast<std::string*>(queued.lParam);
            CefQuitMessageLoop();return 0;}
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
        ShowWindow(window_,SW_SHOW);UpdateWindow(window_);SetTimer(window_,2,800,nullptr);
        auto initial=std::make_unique<std::string>(smoke_?data_page("<title>Jaura smoke</title><h1>CEF works</h1>"):home_url());
        if(!PostMessageW(window_,WM_NEW_TAB,0,reinterpret_cast<LPARAM>(initial.get())))return false;initial.release();
        if(smoke_)SetTimer(window_,1,5000,nullptr);
        return true;
    }
    HWND hwnd()const{return window_;}
    Tab* current(){return active_<tabs_.size()?&tabs_[active_]:nullptr;}
    Tab* find(int id){for(auto& t:tabs_)if(t.browser->GetIdentifier()==id)return &t;return nullptr;}
    bool post(std::function<void()> action){
        auto task=std::make_unique<std::function<void()>>(std::move(action));
        if(!PostMessageW(window_,WM_ACTION,0,reinterpret_cast<LPARAM>(task.get())))return false;
        task.release();return true;
    }
    void update_address(){if(auto* t=current()){
        const auto& url=t->failed_url.empty()?t->url:t->failed_url;
        SetWindowTextW(address_,url.rfind("data:",0)==0?L"":wide(url).c_str());
    }}
    void refresh_security(Tab& t){
        auto old=t.trust;auto next=jaura::Trust::Unavailable;
        auto url=t.failed_url.empty()?t.url:t.failed_url;
        auto lower=jaura::lower(url);
        if(t.cert_error||(!t.failed_url.empty()&&jaura::network_error(t.net_error).certificate))next=jaura::Trust::Invalid;
        else if(!t.failed_url.empty())next=jaura::Trust::Unavailable;
        else if(t.loading||(!t.pending_url.empty()&&t.pending_url!=t.url))next=jaura::Trust::Checking;
        else if(lower.rfind("data:",0)==0)next=jaura::Trust::Internal;
        else if(lower.rfind("http://",0)==0)next=jaura::Trust::Insecure;
        else if(lower.rfind("https://",0)==0){
            auto entry=t.browser->GetHost()->GetVisibleNavigationEntry();
            if(entry&&entry->IsValid()&&entry->GetURL().ToString()==t.url){
                auto ssl=entry->GetSSLStatus();
                if(ssl&&CefIsCertStatusError(ssl->GetCertStatus()))next=jaura::Trust::Invalid;
                else if(ssl&&ssl->IsSecureConnection()&&ssl->GetX509Certificate())
                    next=ssl->GetContentStatus()==SSL_CONTENT_NORMAL_CONTENT?jaura::Trust::Secure:jaura::Trust::Mixed;
            }
        }
        t.trust=next;
        if(&t==current()&&old!=next)InvalidateRect(buttons_[11],nullptr,TRUE);
    }
    void site_info(){
        auto* t=current();if(!t)return;refresh_security(*t);
        std::wstring msg;
        switch(t->trust){
        case jaura::Trust::Secure:msg=L"Connection encrypted and certificate verified.";break;
        case jaura::Trust::Invalid:msg=L"Certificate or TLS connection is invalid. Do not enter passwords or payment details.";break;
        case jaura::Trust::Insecure:msg=L"Not secure: this site uses unencrypted HTTP.";break;
        case jaura::Trust::Mixed:msg=L"Not fully secure: this page contains insecure resources.";break;
        case jaura::Trust::Checking:msg=L"Checking connection security…";break;
        case jaura::Trust::Internal:msg=L"Local Jaura page. No remote certificate.";break;
        default:msg=L"Connection security could not be verified.";break;
        }
        auto url=t->failed_url.empty()?t->url:t->failed_url;
        CefURLParts parts;
        if(jaura::web_url(url)&&CefParseURL(url,parts))msg+=L"\n\nDomain: "+CefString(&parts.host).ToWString();
        auto cert=t->failed_cert;
        if(!cert&&t->trust!=jaura::Trust::Checking&&t->failed_url.empty()){
            auto entry=t->browser->GetHost()->GetVisibleNavigationEntry();
            if(entry&&entry->IsValid()&&entry->GetURL().ToString()==t->url){auto ssl=entry->GetSSLStatus();if(ssl)cert=ssl->GetX509Certificate();}
        }
        if(cert){
            auto subject=cert->GetSubject(),issuer=cert->GetIssuer();
            if(subject)msg+=L"\nCertificate subject: "+subject->GetDisplayName().ToWString();
            if(issuer){msg+=L"\nIssued by: "+issuer->GetDisplayName().ToWString();auto country=issuer->GetCountryName().ToWString();if(!country.empty())msg+=L" ("+country+L")";}
            CefTime expiry;cef_time_from_basetime(cert->GetValidExpiry(),&expiry);auto expires=expiry.GetTimeT();if(expires){std::tm tm{};if(gmtime_s(&tm,&expires)==0){wchar_t date[40]{};wcsftime(date,40,L"%Y-%m-%d %H:%M UTC",&tm);msg+=L"\nCertificate expires: ";msg+=date;}}
        }
        msg+=L"\n\nTLS does not establish that a site is trustworthy, where it is hosted, or when the domain registration expires.";
        MessageBoxW(window_,msg.c_str(),L"Jaura · Site information",MB_OK|(t->trust==jaura::Trust::Secure?MB_ICONINFORMATION:MB_ICONWARNING));
    }
    void sync(){
        auto* t=current();if(!t)return;
        
        refresh_security(*t);InvalidateRect(buttons_[11],nullptr,TRUE);
        EnableWindow(buttons_[0],t->browser->CanGoBack());EnableWindow(buttons_[1],t->browser->CanGoForward());
        InvalidateRect(buttons_[2],nullptr,TRUE);
        std::wstring title=t->title+L" — Jaura";SetWindowTextW(window_,title.c_str());
        InvalidateRect(window_,nullptr,FALSE);
    }
    bool add(const std::string& url){
        if(shutting_||!jau_fn_open_tab_allowed(static_cast<intptr_t>(tabs_.size()),sizeof(void*))){
            if(!shutting_)MessageBeep(MB_ICONWARNING);return false;}
        auto r=content_rect();CefWindowInfo info;info.SetAsChild(content_,CefRect(0,0,std::max(1L,r.right-r.left),std::max(1L,r.bottom-r.top)));
        info.runtime_style=CEF_RUNTIME_STYLE_ALLOY;
        CefBrowserSettings settings;CefRefPtr<Client> client(new Client);
        auto browser=CefBrowserHost::CreateBrowserSync(info,client,url,settings,nullptr,nullptr);
        if(!browser)return false;
        Tab tab;tab.browser=browser;tab.url=url;tab.loading=browser->IsLoading();tabs_.push_back(std::move(tab));activate(tabs_.size()-1);return true;
    }
    void activate(size_t i){if(i>=tabs_.size())return;active_=i;layout();if(auto* t=current()){update_address();t->browser->GetHost()->SetFocus(true);}sync();}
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
        cancel(t);t.failed_url.clear();t.error_page.clear();t.cert_error=0;t.net_error=0;t.failed_cert=nullptr;
        t.pending_url=url;t.loading=true;t.trust=jaura::Trust::Checking;
        if(&t==current()){SetWindowTextW(address_,url.rfind("data:",0)==0?L"":wide(url).c_str());sync();}
        t.browser->GetMainFrame()->LoadURL(url);if(&t==current())t.browser->GetHost()->SetFocus(true);
    }
    void go(){
        auto* t=current();if(!t||t->closing)return;
        auto dest=jaura::resolve(utf8(text_of(address_)));
        switch(dest.kind){
        case jaura::Destination::Empty:home();break;
        case jaura::Destination::Web:load(*t,dest.value);break;
        case jaura::Destination::Search:search(*t,dest.value);break;
        default:MessageBoxW(window_,L"Enter a valid HTTP or HTTPS address, or a search phrase.",L"Jaura · Unsupported address",MB_OK|MB_ICONWARNING);break;
        }
    }
    void home(){if(auto* t=current())load(*t,home_url());}
    void reload(){if(auto* t=current()){cancel(*t);if(t->loading)t->browser->StopLoad();else if(!t->failed_url.empty()){auto url=t->failed_url;load(*t,url);}else t->browser->Reload();}}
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
        std::string page=R"(<!doctype html><html lang="fa" dir="rtl"><meta charset="utf-8"><meta name="viewport" content="width=device-width, initial-scale=1"><meta http-equiv="Content-Security-Policy" content="default-src 'none'; style-src 'unsafe-inline'; form-action https://www.google.com; base-uri 'none'"><title>نتایج جست‌وجو · Jaura</title><style>
*{box-sizing:border-box}body{margin:0;color:#242830;background:#fff;font:15px "Segoe UI",Tahoma,sans-serif}header{border-bottom:1px solid #e8ebee;padding:26px 5vw 0}.top{display:flex;gap:26px;align-items:center;flex-wrap:wrap}.brand{font-size:29px;font-weight:750;color:#234e9d;letter-spacing:-1.6px;direction:ltr}form{width:min(650px,100%);display:flex;align-items:center;gap:12px;border:1px solid #dfe3e9;border-radius:26px;padding:5px 16px;box-shadow:0 2px 6px #2233550b}form:focus-within{border-color:#8ba9dc;box-shadow:0 3px 12px #2459b417}input{min-width:0;flex:1;background:none;border:0;outline:0;font:inherit;padding:12px 0;color:#242830}button{border:0;background:#2459b4;color:white;border-radius:50%;width:36px;height:36px;display:grid;place-items:center;cursor:pointer}button svg{width:20px;height:20px}.nav{color:#2459b4;display:inline-block;padding:22px 4px 12px;border-bottom:3px solid #2459b4;font-weight:600;margin-inline-start:105px}main{max-width:790px;margin:0 5vw;padding:26px 12px 60px}.meta{color:#767e89;font-size:13px;margin:0 0 25px}article{padding:0 0 30px;margin-bottom:12px}.source{display:flex;gap:10px;align-items:center;margin-bottom:8px}.earth{color:#3860a8;background:#edf2fa;width:32px;height:32px;border-radius:50%;display:grid;place-items:center;flex-shrink:0}.earth svg{width:19px;height:19px}.host{font-size:14px;color:#303740;font-weight:600}.path{font-size:12px;color:#6b7480;max-width:610px;overflow:hidden;text-overflow:ellipsis;white-space:nowrap;direction:ltr;text-align:right}article>a{font-size:20px;color:#214eaa;text-decoration:none;line-height:1.55}article>a:hover{text-decoration:underline}article p{font-size:15px;line-height:1.8;color:#555f6b;margin:5px 0;overflow-wrap:anywhere}.more{display:inline-block;color:#2459b4;border:1px solid #dce5f4;border-radius:12px;padding:12px 20px;text-decoration:none}a:focus-visible,button:focus-visible{outline:2px solid #2459b4;outline-offset:3px}@media(max-width:620px){.top{gap:12px}.nav{margin-inline-start:0}header{padding-top:16px}}
</style><header><div class="top"><div class="brand">Jaura<svg width="12" height="12" viewBox="0 0 12 12" aria-hidden="true"><circle cx="7" cy="7" r="4" fill="#7fa7ec"/></svg></div><form action="https://www.google.com/search" method="get" role="search"><input aria-label="جست‌وجو" name="q" maxlength="2000" required value=")";
        page+=jaura::html(query);
        page+=R"("><button aria-label="جست‌وجو"><svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2"><circle cx="10.5" cy="10.5" r="6.5"/><path d="m16 16 4 4" stroke-linecap="round"/></svg></button></form></div><div class="nav">وب</div></header><main><p class="meta">نتایج وب · Google Programmable Search</p>)";
        size_t count=0;if(items)for(size_t i=0;i<items->GetSize()&&i<10;++i){
            auto item=items->GetDictionary(i);if(!item)continue;auto link=item->GetString("link").ToString();
            CefURLParts parts;if(!jaura::web_url(link)||!CefParseURL(link,parts))continue;
            auto host=CefString(&parts.host).ToString();if(host.empty())continue;
            page+=R"(<article><div class="source"><span class="earth"><svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.5"><circle cx="12" cy="12" r="9"/><path d="M3 12h18M12 3c-6 6-6 12 0 18 6-6 6-12 0-18Z"/></svg></span><div><div class="host">)";
            page+=jaura::html(host)+"</div><div class=path>"+jaura::html(link)+"</div></div></div><a href=\""+jaura::html(link)+"\">"+jaura::html(item->GetString("title").ToString())+"</a><p>"+jaura::html(item->GetString("snippet").ToString())+"</p></article>";++count;
        }
        if(!count)page+="<h2>نتیجه‌ای یافت نشد.</h2><p>عبارت دیگری را امتحان کنید.</p>";
        page+="<a class=more href=\""+jaura::html(jaura::google(query)+"&source=jaura")+"\">نتایج بیشتر در گوگل</a></main></html>";
        t->search_page=data_page(page);load(*t,t->search_page);
    }
    void close_current(){if(auto* t=current()){if(t->closing)return;cancel(*t);t->browser->GetHost()->CloseBrowser(false);}}
    void closed(int id){
        auto it=std::find_if(tabs_.begin(),tabs_.end(),[&](const Tab& t){return t.browser->GetIdentifier()==id;});
        if(it==tabs_.end())return;
        size_t index=static_cast<size_t>(it-tabs_.begin());cancel(*it);tabs_.erase(it);
        if(tabs_.empty()){DestroyWindow(window_);return;}
        if(index<active_)--active_;else if(index==active_)active_=static_cast<size_t>(jau_fn_tab_after_close(index,tabs_.size()));
        if(!shutting_){activate(active_);}
    }
    void shutdown(){
        if(shutting_)return;shutting_=true;
        if(tabs_.empty()){DestroyWindow(window_);return;}
        std::vector<CefRefPtr<CefBrowser>> list;
        for(auto& t:tabs_){t.closing=true;cancel(t);list.push_back(t.browser);}
        for(auto& b:list)b->GetHost()->CloseBrowser(true);
    }
    void address(int id,const std::string& value){if(auto* t=find(id)){
        t->url=value;t->pending_url=value;
        if(internal(t->browser)&&t->browser->GetHost()->HasDevTools())t->browser->GetHost()->CloseDevTools();
        if(t==current()){if(GetFocus()!=address_)update_address();sync();}
    }}
    bool before_browse(int id,const std::string& url,bool gesture){
        auto* t=find(id);if(!t)return false;
        if(gesture&&!apiKey_.empty()&&!apiCx_.empty()&&(t->url==home_url()||(!t->search_page.empty()&&t->url==t->search_page))){
            constexpr char prefix[]="https://www.google.com/search?q=";
            if(url.rfind(prefix,0)==0){
                auto q=url.substr(sizeof(prefix)-1);q=q.substr(0,q.find('&'));
                auto query=CefURIDecode(q,true,static_cast<cef_uri_unescape_rule_t>(UU_NORMAL|UU_SPACES|UU_PATH_SEPARATORS|UU_URL_SPECIAL_CHARS_EXCEPT_PATH_SEPARATORS|UU_REPLACE_PLUS_WITH_SPACE)).ToString();
                if(url.find("&source=jaura")==std::string::npos&&!query.empty()&&query.size()<=8192){return post([this,id,query]{if(auto* tab=find(id);tab&&!tab->closing)search(*tab,query);});}
            }
        }
        ++t->navigation;
        if(t->error_page.empty()||url!=t->error_page){
            cancel(*t);t->failed_url.clear();t->error_page.clear();t->cert_error=0;t->net_error=0;t->failed_cert=nullptr;
        }
        t->pending_url=url;t->loading=true;refresh_security(*t);return false;
    }
    void certificate(int id,int code,const std::string& url,CefRefPtr<CefSSLInfo> info){
        auto* t=find(id);if(!t||t->pending_url!=url)return;
        t->cert_error=code;t->failed_cert=info?info->GetX509Certificate():nullptr;refresh_security(*t);
    }
    void failed(int id,int code,const std::string& url){
        auto* t=find(id);if(!t||t->closing||!jaura::web_url(url)||code==-3)return;
        if(!t->pending_url.empty()&&t->pending_url!=url&&t->url!=url)return;
        if(t->cert_error)code=t->cert_error;
        auto explanation=jaura::network_error(code);
        t->failed_url=url;t->net_error=code;
        std::string page=R"(<html lang="en"><meta charset="utf-8"><meta name="viewport" content="width=device-width"><meta http-equiv="Content-Security-Policy" content="default-src 'none'; style-src 'unsafe-inline'; base-uri 'none'"><title>Jaura · Connection error</title><style>body{margin:0;background:#fff;color:#20242a;font:16px 'Segoe UI',sans-serif}main{max-width:560px;margin:12vh auto;padding:24px}svg{color:#b43e31;width:60px;height:60px}h1{font-size:30px;font-weight:600;letter-spacing:-.7px}p{line-height:1.6;color:#5e6671}.url{overflow-wrap:anywhere;font-size:13px;background:#f4f6f8;padding:12px;border-radius:8px}a{display:inline-block;padding:11px 20px;text-decoration:none;background:#2459b4;color:white;border-radius:8px;font-weight:600}small{display:block;color:#737b85;margin:24px 0}</style><main><svg viewBox="0 0 64 64" fill="none" stroke="currentColor" stroke-width="3"><path d="M32 6 59 54H5L32 6Z" stroke-linejoin="round"/><path d="M32 22v15m0 7v2" stroke-linecap="round"/></svg><h1>)";
        page+=explanation.heading;page+="</h1><p>";page+=explanation.advice;
        page+="</p><p class=url>"+jaura::html(url)+"</p><small>JAURA · Network error "+std::to_string(code)+"</small><a href=\""+jaura::html(url)+"\">Try again</a></main></html>";
        t->error_page=data_page(page);auto error=t->error_page;auto nav=t->navigation;
        if(t==current()){update_address();sync();}
        post([this,id,error,nav]{auto* tab=find(id);if(tab&&!tab->closing&&tab->navigation==nav&&tab->error_page==error)tab->browser->GetMainFrame()->LoadURL(error);});
    }
    bool permission(int id,unsigned requested_navigation,const std::string& origin,const std::wstring& names){
        auto* t=find(id);
        if(!t||t!=current()||t->closing||shutting_||permission_open_||t->navigation!=requested_navigation||!t->failed_url.empty()||jaura::lower(t->url).rfind("https://",0)!=0)return false;
        CefURLParts parts;
        if(!CefParseURL(origin,parts)||CefString(&parts.scheme).ToString()!="https")return false;
        uint64_t navigation=t->navigation;
        auto host=CefString(&parts.host).ToWString(),port=CefString(&parts.port).ToWString();
        if(host.empty())return false;
        std::wstring message=L"Allow this website to access the following?\n\nhttps://"+host+(port.empty()?L"":L":"+port)+L"\n\n"+names+L"\n\nOnly allow if you trust this site.";
        permission_open_=true;
        bool yes=MessageBoxW(window_,message.c_str(),L"Jaura · Site permission",MB_YESNO|MB_ICONQUESTION|MB_DEFBUTTON2)==IDYES;
        permission_open_=false;
        t=find(id);return yes&&t&&t==current()&&!t->closing&&!shutting_&&t->navigation==navigation;
    }
    void title(int id,const std::wstring& title){
        if(auto* t=find(id)){t->title=title.empty()?L"زبانه جدید":title.substr(0,200);sync();
            if(smoke_&&!smoke_ok_&&title==L"Jaura smoke"){
                smoke_ok_=true;HANDLE f=CreateFileW(wide(smoke_file_).c_str(),GENERIC_WRITE,0,nullptr,CREATE_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);
                if(f!=INVALID_HANDLE_VALUE){const char msg[]="CEF rendered a page\n";DWORD n;WriteFile(f,msg,sizeof(msg)-1,&n,nullptr);CloseHandle(f);}
                PostMessageW(window_,WM_CLOSE,0,0);
            }
        }
    }
    void loading(int id,bool value){if(auto* t=find(id)){t->loading=value;if(!value)t->pending_url=t->url;sync();}}
};
bool Client::OnContextMenuCommand(CefRefPtr<CefBrowser> browser,CefRefPtr<CefFrame>,CefRefPtr<CefContextMenuParams> params,int command,EventFlags){
    if(command!=MENU_ID_USER_FIRST)return false;
    if(!shell||Shell::internal(browser))return true;
    CefWindowInfo info;Shell::dev_window(info,shell->hwnd());
    CefBrowserSettings settings;browser->GetHost()->ShowDevTools(info,nullptr,settings,CefPoint(params->GetXCoord(),params->GetYCoord()));return true;
}
bool Client::OnBeforeBrowse(CefRefPtr<CefBrowser> b,CefRefPtr<CefFrame> f,CefRefPtr<CefRequest> request,bool gesture,bool){
    return shell&&f->IsMain()&&shell->before_browse(b->GetIdentifier(),request->GetURL().ToString(),gesture);
}
bool Client::OnCertificateError(CefRefPtr<CefBrowser> b,cef_errorcode_t code,const CefString& url,CefRefPtr<CefSSLInfo> info,CefRefPtr<CefCallback>){
    if(shell)shell->certificate(b->GetIdentifier(),static_cast<int>(code),url.ToString(),info);
    return false; // Never bypass Chromium certificate validation.
}
void Client::OnLoadError(CefRefPtr<CefBrowser> b,CefRefPtr<CefFrame> f,ErrorCode code,const CefString&,const CefString& url){
    if(shell&&f->IsMain())shell->failed(b->GetIdentifier(),static_cast<int>(code),url.ToString());
}
bool Client::OnRequestMediaAccessPermission(CefRefPtr<CefBrowser> b,CefRefPtr<CefFrame>,const CefString& origin,uint32_t mask,CefRefPtr<CefMediaAccessCallback> callback){
    const wchar_t* labels[]={L"Microphone",L"Camera",L"System audio capture",L"Screen sharing"};
    std::wstring names;
    for(unsigned i=0;i<4;++i)if(mask&(1u<<i))names+=std::wstring(L"• ")+labels[i]+L"\n";
    auto id=b->GetIdentifier();auto* t=shell?shell->find(id):nullptr;
    if(!t||!mask||(mask&~15u)){callback->Cancel();return true;}
    auto nav=t->navigation;auto source=origin.ToString();
    if(!shell->post([id,nav,source,names,mask,callback]{
        if(shell&&shell->permission(id,nav,source,names))callback->Continue(mask);
        else callback->Cancel();
    }))callback->Cancel();
    return true;
}
bool Client::OnShowPermissionPrompt(CefRefPtr<CefBrowser> b,uint64_t prompt_id,const CefString& origin,uint32_t mask,CefRefPtr<CefPermissionPromptCallback> callback){
    // Bit positions are from cef_permission_request_types_t. Unknown future
    // capabilities are denied rather than granted under a generic label.
    const wchar_t* labels[]={L"Augmented reality",L"Camera pan/tilt/zoom",L"Camera",L"Captured window control",L"Clipboard",L"Top-level storage access",L"Disk quota",L"Local fonts",L"Location",L"Hand tracking",L"Identity provider",L"Idle detection",L"Microphone",L"MIDI devices",L"Multiple downloads",L"Notifications",L"Keyboard lock",L"Pointer lock",L"Protected media identifiers",L"Protocol handler",L"Storage access",L"Virtual reality",L"Web app installation",L"Window management",L"File system access",L"Local network access",L"Local network",L"Loopback network",L"Sensors",L"Ambient login"};
    std::wstring names;
    for(unsigned i=0;i<30;++i)if(mask&(1u<<i))names+=std::wstring(L"• ")+labels[i]+L"\n";
    auto id=b->GetIdentifier();auto* t=shell?shell->find(id):nullptr;
    if(!t||!mask||(mask&~((1u<<30)-1))){callback->Continue(CEF_PERMISSION_RESULT_DENY);return true;}
    auto nav=t->navigation;auto source=origin.ToString();
    pending_prompts_.insert(prompt_id);CefRefPtr<Client> self(this);
    if(!shell->post([self,id,nav,source,names,prompt_id,callback]{
        if(!self->pending_prompts_.count(prompt_id))return;
        bool allow=shell&&shell->permission(id,nav,source,names);
        if(self->pending_prompts_.erase(prompt_id))callback->Continue(allow?CEF_PERMISSION_RESULT_ACCEPT:CEF_PERMISSION_RESULT_DENY);
    })){pending_prompts_.erase(prompt_id);callback->Continue(CEF_PERMISSION_RESULT_DENY);}
    return true;
}
void Client::OnDismissPermissionPrompt(CefRefPtr<CefBrowser>,uint64_t id,cef_permission_request_result_t){pending_prompts_.erase(id);}
void Client::OnBeforeClose(CefRefPtr<CefBrowser> b){if(shell)shell->closed(b->GetIdentifier());}
void Client::OnAddressChange(CefRefPtr<CefBrowser> b,CefRefPtr<CefFrame> f,const CefString& url){if(shell&&f->IsMain())shell->address(b->GetIdentifier(),url.ToString());}
void Client::OnTitleChange(CefRefPtr<CefBrowser> b,const CefString& title){if(shell)shell->title(b->GetIdentifier(),title.ToWString());}
void Client::OnLoadingStateChange(CefRefPtr<CefBrowser> b,bool loading,bool,bool){if(shell)shell->loading(b->GetIdentifier(),loading);}
bool Client::OnPreKeyEvent(CefRefPtr<CefBrowser>,const CefKeyEvent& e,CefEventHandle,bool*){
    return shell&&e.type==KEYEVENT_RAWKEYDOWN&&shell->shortcut(e.windows_key_code,(e.modifiers&EVENTFLAG_CONTROL_DOWN)!=0,(e.modifiers&EVENTFLAG_SHIFT_DOWN)!=0);
}
bool Client::OnBeforePopup(CefRefPtr<CefBrowser>,CefRefPtr<CefFrame>,int,const CefString& url,const CefString&,cef_window_open_disposition_t,bool gesture,const CefPopupFeatures&,CefWindowInfo&,CefRefPtr<CefClient>&,CefBrowserSettings&,CefRefPtr<CefDictionaryValue>&,bool*){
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
    wchar_t exePath[32768]{};DWORD exeLength=GetModuleFileNameW(nullptr,exePath,32768);
    if(!exeLength||exeLength>=32768)return 2;
    CefString(&settings.browser_subprocess_path)=std::wstring(exePath,exeLength);
    SetCurrentProcessExplicitAppUserModelID(L"DeathAmir.Jaura.Browser");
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

