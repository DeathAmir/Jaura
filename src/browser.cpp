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
#include <unordered_map>
#include <fstream>
#include <sstream>
#include <iterator>
#include <shlobj.h>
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
#include "profile_store.h"
#include "lucide_icons.h"
#include "include/cef_request_context.h"
#include "include/cef_cookie.h"
#include "home_html.h"
#include "chrome_html.h"
#include "include/cef_v8.h"
#include "include/cef_render_process_handler.h"
#include "include/cef_process_message.h"

namespace {
constexpr COLORREF BG=RGB(255,255,255), PANEL=RGB(245,246,248), LINE=RGB(222,225,230),
    TEXT=RGB(30,33,38), MUTED=RGB(100,105,114), ACCENT=RGB(42,94,180);
enum : int {ID_BACK=101,ID_FORWARD,ID_RELOAD,ID_HOME,ID_GO,ID_ADD,ID_CLOSE,ID_MIN,ID_MAX,ID_EXIT,ID_DEV,ID_SECURITY,ID_MENU,ID_HISTORY=200,ID_DOWNLOADS,ID_PRIVATE,ID_COOKIE_ALLOW,ID_COOKIE_BLOCK,ID_COOKIE_CLEAR,ID_COOKIE_SITE_ALLOW,ID_COOKIE_SITE_BLOCK};
constexpr UINT WM_NEW_TAB=WM_APP+1, WM_ACTION=WM_APP+2, WM_CLOSE_HOST=WM_APP+3, WM_FINISH_CLOSE=WM_APP+4;
std::string data_page(const std::string& content) {
    return "data:text/html;base64,"+CefBase64Encode(content.data(),content.size()).ToString();
}
const std::string& private_home_url(){
    static const std::string value=data_page(std::string(R"(<html lang="en"><meta charset="utf-8"><meta name="viewport" content="width=device-width"><meta http-equiv="Content-Security-Policy" content="default-src 'none'; style-src 'unsafe-inline'; form-action https://www.google.com; base-uri 'none'"><title>Private browsing · Jaura</title><style>body{background:#fff;font:16px 'Segoe UI',sans-serif;color:#25283a;text-align:center;margin:15vh auto;max-width:620px;padding:24px}svg{width:64px;height:64px;color:#62549a}h1{font-size:38px;letter-spacing:-1px}p{color:#606578;line-height:1.6}form{display:flex;padding:7px;border:1px solid #d5d9e3;border-radius:32px;margin:32px 0}input{flex:1;min-width:0;border:0;outline:none;border-radius:30px;font:inherit;padding:12px}button{background:#6356a0;color:white;border:0;border-radius:28px;padding:12px 24px;font:inherit;cursor:pointer}</style>)")+lucide::venetian_mask+R"(<h1>Private browsing</h1><p>Jaura will not save your browsing history, cookies or download history after this private session ends. Files you explicitly save remain on your device. Websites and your network provider may still see your activity.</p><form action="https://www.google.com/search" method="get"><input name="q" aria-label="Search" placeholder="Search privately" required maxlength="2000"><button>Search</button></form><p><a style="color:#62549a;margin:12px" href="https://jaura.invalid/home/downloads">Downloads</a><a style="color:#62549a;margin:12px" href="https://jaura.invalid/home/cookies">Cookies</a></p></html>)");
    return value;
}
const std::string& chrome_url(){
    static const std::string value=data_page(std::string(reinterpret_cast<const char*>(CHROME_HTML),sizeof CHROME_HTML));
    return value;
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

// Only the isolated, app-owned browser receives the privileged bridge.
// Web tabs have a different CefClient, cannot navigate this view, and cannot
// send commands to it even if they copy the HTML.
class ChromeClient final:public CefClient,public CefLifeSpanHandler,public CefRequestHandler,
    public CefLoadHandler,public CefContextMenuHandler,public CefKeyboardHandler {
public:
    CefRefPtr<CefLifeSpanHandler> GetLifeSpanHandler() override{return this;}
    CefRefPtr<CefRequestHandler> GetRequestHandler() override{return this;}
    CefRefPtr<CefLoadHandler> GetLoadHandler() override{return this;}
    CefRefPtr<CefContextMenuHandler> GetContextMenuHandler() override{return this;}
    CefRefPtr<CefKeyboardHandler> GetKeyboardHandler() override{return this;}
    bool OnBeforeBrowse(CefRefPtr<CefBrowser>,CefRefPtr<CefFrame> frame,CefRefPtr<CefRequest> request,bool,bool) override{
        auto url=request->GetURL().ToString();
        return !frame->IsMain()||(url!=chrome_url()&&url!="about:blank");
    }
    bool OnBeforePopup(CefRefPtr<CefBrowser>,CefRefPtr<CefFrame>,int,const CefString&,const CefString&,
        cef_window_open_disposition_t,bool,const CefPopupFeatures&,CefWindowInfo&,CefRefPtr<CefClient>&,
        CefBrowserSettings&,CefRefPtr<CefDictionaryValue>&,bool*) override{return true;}
    void OnBeforeContextMenu(CefRefPtr<CefBrowser>,CefRefPtr<CefFrame>,CefRefPtr<CefContextMenuParams>,CefRefPtr<CefMenuModel> model) override{model->Clear();}
    void OnAfterCreated(CefRefPtr<CefBrowser>) override;
    void OnLoadEnd(CefRefPtr<CefBrowser>,CefRefPtr<CefFrame>,int) override;
    bool DoClose(CefRefPtr<CefBrowser>) override;
    void OnBeforeClose(CefRefPtr<CefBrowser>) override;
    bool OnPreKeyEvent(CefRefPtr<CefBrowser>,const CefKeyEvent&,CefEventHandle,bool*) override;
    bool OnProcessMessageReceived(CefRefPtr<CefBrowser>,CefRefPtr<CefFrame>,CefProcessId,CefRefPtr<CefProcessMessage>) override;
private:IMPLEMENT_REFCOUNTING(ChromeClient);
};

class ChromeBridge final:public CefV8Handler{
public:
    bool Execute(const CefString&,CefRefPtr<CefV8Value>,const CefV8ValueList& args,CefRefPtr<CefV8Value>& result,CefString&) override{
        result=CefV8Value::CreateBool(false);
        if(args.size()!=1||!args[0]->IsString())return true;
        auto payload=args[0]->GetStringValue();if(payload.length()>16384)return true;
        auto context=CefV8Context::GetCurrentContext();auto frame=context?context->GetFrame():nullptr;
        if(!frame||!frame->IsMain())return true;
        auto message=CefProcessMessage::Create("Jaura.Chrome.Command");message->GetArgumentList()->SetString(0,payload);
        frame->SendProcessMessage(PID_BROWSER,message);result=CefV8Value::CreateBool(true);return true;
    }
private:IMPLEMENT_REFCOUNTING(ChromeBridge);
};

class Client final : public CefClient, public CefLifeSpanHandler, public CefDisplayHandler,
                      public CefLoadHandler, public CefKeyboardHandler, public CefDownloadHandler, public CefContextMenuHandler,
                      public CefRequestHandler, public CefPermissionHandler {
    bool private_mode_;
    uint64_t private_epoch_;
public:
    Client(bool private_mode=false,uint64_t epoch=0):private_mode_(private_mode),private_epoch_(epoch){}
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
    bool DoClose(CefRefPtr<CefBrowser>) override;
    void OnBeforeClose(CefRefPtr<CefBrowser>) override;
    void OnAddressChange(CefRefPtr<CefBrowser>,CefRefPtr<CefFrame>,const CefString&) override;
    void OnTitleChange(CefRefPtr<CefBrowser>,const CefString&) override;
    void OnLoadingStateChange(CefRefPtr<CefBrowser>,bool,bool,bool) override;
    bool OnPreKeyEvent(CefRefPtr<CefBrowser>,const CefKeyEvent&,CefEventHandle,bool*) override;
    bool OnBeforePopup(CefRefPtr<CefBrowser>,CefRefPtr<CefFrame>,int,const CefString&,const CefString&,
        cef_window_open_disposition_t,bool,const CefPopupFeatures&,CefWindowInfo&,CefRefPtr<CefClient>&,
        CefBrowserSettings&,CefRefPtr<CefDictionaryValue>&,bool*) override;
    void OnLoadEnd(CefRefPtr<CefBrowser>,CefRefPtr<CefFrame>,int) override;
    bool OnBeforeDownload(CefRefPtr<CefBrowser>,CefRefPtr<CefDownloadItem>,const CefString&,CefRefPtr<CefBeforeDownloadCallback>) override;
    void OnDownloadUpdated(CefRefPtr<CefBrowser>,CefRefPtr<CefDownloadItem>,CefRefPtr<CefDownloadItemCallback>) override;
private:
    std::unordered_set<uint64_t> pending_prompts_;
    IMPLEMENT_REFCOUNTING(Client);
};

struct Tab {
    HWND host=nullptr;
    CefRefPtr<CefBrowser> browser;
    CefRefPtr<CefURLRequest> request;
    std::wstring title=L"New tab";
    std::string url;
    unsigned serial=0;
    bool loading=false,closing=false;
    std::string pending_url,failed_url,error_page,search_page;
    int cert_error=0,net_error=0;
    unsigned navigation=0;
    bool private_mode=false;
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
    HINSTANCE instance_; HWND window_=nullptr, content_=nullptr, chrome_host_=nullptr;
    CefRefPtr<CefBrowser> chrome_;
    CefRefPtr<CefRequestContext> chrome_context_;
    bool chrome_ready_=false,chrome_closing_=false,smoke_started_=false,download_choose_=false;
    std::string panel_,prompt_title_,prompt_text_,last_state_;
    std::function<void(bool)> prompt_callback_;
    std::chrono::steady_clock::time_point prompt_deadline_;
    int permission_tab_=-1;unsigned permission_navigation_=0;
    std::vector<Tab> tabs_;
    CefRefPtr<CefRequestContext> private_context_;
    uint64_t private_epoch_=0,next_download_id_=1;
    std::filesystem::path store_dir_;
    std::vector<jaura::Visit> visits_;
    std::vector<jaura::DownloadRecord> downloads_;
    std::unordered_map<uint64_t,CefRefPtr<CefDownloadItemCallback>> download_callbacks_;
    std::unordered_map<uint32_t,uint64_t> regular_downloads_,private_downloads_;
     size_t active_=0; bool shutting_=false;
    std::string apiKey_=env("JAURA_GOOGLE_API_KEY"),apiCx_=env("JAURA_GOOGLE_CX");
    bool smoke_=false,smoke_ok_=false;std::string smoke_file_;
    int width_=0,height_=0,dpi_=96;
    int px(int n)const{return MulDiv(n,dpi_,96);}
    int chrome_height()const{return px(96);}
    RECT content_rect()const{return {0,chrome_height(),width_,std::max(chrome_height(),height_)};}
    static LRESULT CALLBACK wndproc(HWND w,UINT m,WPARAM p,LPARAM l){
        Shell* self=reinterpret_cast<Shell*>(GetWindowLongPtrW(w,GWLP_USERDATA));
        if(m==WM_NCCREATE){self=static_cast<Shell*>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams);self->window_=w;SetWindowLongPtrW(w,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(self));}
        return self?self->message(m,p,l):DefWindowProcW(w,m,p,l);
    }
    void create_controls(){
        dpi_=static_cast<int>(GetDpiForWindow(window_));if(!dpi_)dpi_=96;
        const DWORD style=WS_CHILD|WS_VISIBLE|WS_CLIPCHILDREN|WS_CLIPSIBLINGS;
        content_=CreateWindowExW(0,L"STATIC",L"",style,0,0,0,0,window_,nullptr,instance_,nullptr);
        chrome_host_=CreateWindowExW(0,L"STATIC",L"",style,0,0,0,0,window_,nullptr,instance_,nullptr);
    }
    void layout(){
        RECT rc{};GetClientRect(window_,&rc);width_=rc.right;height_=rc.bottom;
        if(!content_||!chrome_host_)return;
        auto r=content_rect();int ch=panel_.empty()?std::min(height_,chrome_height()):height_;
        SetWindowPos(content_,HWND_BOTTOM,r.left,r.top,std::max(0L,r.right-r.left),std::max(0L,r.bottom-r.top),SWP_NOACTIVATE);
        ShowWindow(content_,panel_.empty()?SW_SHOWNA:SW_HIDE);
        SetWindowPos(chrome_host_,HWND_TOP,0,0,std::max(1,width_),std::max(1,ch),SWP_NOACTIVATE|SWP_SHOWWINDOW);
        if(chrome_){auto child=chrome_->GetHost()->GetWindowHandle();if(child&&child!=chrome_host_&&child!=window_)
            SetWindowPos(child,HWND_TOP,0,0,std::max(1,width_),std::max(1,ch),SWP_NOACTIVATE|SWP_SHOWWINDOW);}
        for(size_t i=0;i<tabs_.size();++i){
            auto& tab=tabs_[i];if(!tab.host||!IsWindow(tab.host))continue;
            SetWindowPos(tab.host,HWND_TOP,0,0,std::max(1L,r.right-r.left),std::max(1L,r.bottom-r.top),SWP_NOACTIVATE);
            HWND child=tab.browser->GetHost()->GetWindowHandle();
            if(child&&child!=tab.host&&child!=window_)
                SetWindowPos(child,HWND_TOP,0,0,std::max(1L,r.right-r.left),std::max(1L,r.bottom-r.top),SWP_NOACTIVATE);
            ShowWindow(tab.host,i==active_?SW_SHOWNA:SW_HIDE);
        }
    }
    LRESULT message(UINT m,WPARAM p,LPARAM l){
        switch(m){
        case WM_NCCALCSIZE:if(p){if(IsZoomed(window_)){auto* n=reinterpret_cast<NCCALCSIZE_PARAMS*>(l);MONITORINFO mi{sizeof(mi)};if(GetMonitorInfoW(MonitorFromWindow(window_,MONITOR_DEFAULTTONEAREST),&mi))n->rgrc[0]=mi.rcWork;}return 0;}return DefWindowProcW(window_,m,p,l);
        case WM_NCHITTEST:{POINT pt{static_cast<short>(LOWORD(l)),static_cast<short>(HIWORD(l))};ScreenToClient(window_,&pt);int e=px(5);if(!IsZoomed(window_)){bool left=pt.x<e,right=pt.x>=width_-e,top=pt.y<e,bottom=pt.y>=height_-e;if(top)return left?HTTOPLEFT:right?HTTOPRIGHT:HTTOP;if(bottom)return left?HTBOTTOMLEFT:right?HTBOTTOMRIGHT:HTBOTTOM;if(left)return HTLEFT;if(right)return HTRIGHT;}return HTCLIENT;}
        case WM_CREATE:create_controls();return content_&&chrome_host_?0:-1;
        case WM_GETMINMAXINFO:{auto* mm=reinterpret_cast<MINMAXINFO*>(l);mm->ptMinTrackSize={px(560),px(350)};return 0;}
        case WM_SIZE:if(content_)layout();return 0;
        case WM_DPICHANGED:{dpi_=HIWORD(p);auto* r=reinterpret_cast<RECT*>(l);SetWindowPos(window_,nullptr,r->left,r->top,r->right-r->left,r->bottom-r->top,SWP_NOZORDER|SWP_NOACTIVATE);layout();return 0;}
        case WM_ERASEBKGND:return 1;
        case WM_PAINT:{PAINTSTRUCT ps;auto dc=BeginPaint(window_,&ps);fill(dc,ps.rcPaint,BG);EndPaint(window_,&ps);return 0;}
        case WM_ACTION:{std::unique_ptr<std::function<void()>> action(reinterpret_cast<std::function<void()>*>(l));if(!shutting_)(*action)();return 0;}
        case WM_NEW_TAB:{std::unique_ptr<std::string> url(reinterpret_cast<std::string*>(l));if(!shutting_){trace("create content tab");add(*url,p!=0);trace("content tab created");maybe_smoke();}return 0;}
        case WM_TIMER:
            if(p==1&&smoke_){trace("smoke deadline");KillTimer(window_,1);shutdown();}else if(p==2){
                if(prompt_callback_&&std::chrono::steady_clock::now()>=prompt_deadline_)dismiss();
                sync();
            }return 0;
        case WM_CLOSE_HOST:{
            HWND host=reinterpret_cast<HWND>(l);
            bool owned=host&&(host==chrome_host_||std::any_of(tabs_.begin(),tabs_.end(),[host](const Tab& t){return t.host==host;}));
            if(owned&&IsWindow(host)){trace("destroy browser host");DestroyWindow(host);}return 0;}
        case WM_FINISH_CLOSE:if(shutting_&&tabs_.empty()&&!chrome_)DestroyWindow(window_);return 0;
        case WM_CLOSE:shutdown();return 0;
        case WM_DESTROY:{KillTimer(window_,1);KillTimer(window_,2);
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
    ~Shell()=default;
    void trace(const std::string& line){if(smoke_){std::ofstream f(std::filesystem::path(wide(smoke_file_+".trace")),std::ios::app);f<<line<<"\n";}}
    bool init(){
        trace("native window initialization");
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
        read_profile();
        ShowWindow(window_,SW_SHOW);UpdateWindow(window_);layout();
        CefRequestContextSettings cs;cs.persist_session_cookies=false;chrome_context_=CefRequestContext::CreateContext(cs,nullptr);
        if(!chrome_context_)return false;
        CefWindowInfo chrome_info;chrome_info.SetAsChild(chrome_host_,CefRect(0,0,std::max(1,width_),chrome_height()));
        chrome_info.runtime_style=CEF_RUNTIME_STYLE_ALLOY;
        CefBrowserSettings chrome_settings;chrome_settings.background_color=0xffffffff;
        auto extra=CefDictionaryValue::Create();extra->SetBool("jaura_trusted_chrome",true);
        trace("schedule HTML chrome creation");
        // OnContextInitialized runs before CefRunMessageLoop. Use asynchronous
        // creation so Chromium's renderer handshake cannot block the UI pump.
        if(!CefBrowserHost::CreateBrowser(chrome_info,new ChromeClient,chrome_url(),chrome_settings,extra,chrome_context_))return false;
        layout();SetTimer(window_,2,500,nullptr);
        if(smoke_)SetTimer(window_,1,30000,nullptr);
        return true;
    }
    void chrome_created(CefRefPtr<CefBrowser> browser){
        trace("HTML chrome browser created");
        chrome_=browser;
        if(shutting_){close_chrome();return;}
        layout();
        auto initial=std::make_unique<std::string>(smoke_?data_page("<title>Jaura smoke</title><h1>CEF works</h1>"):home_url());
        if(PostMessageW(window_,WM_NEW_TAB,0,reinterpret_cast<LPARAM>(initial.get())))initial.release();
        else shutdown();
    }
    HWND hwnd()const{return window_;}
    Tab* current(){return active_<tabs_.size()?&tabs_[active_]:nullptr;}
    Tab* find(int id){for(auto& t:tabs_)if(t.browser->GetIdentifier()==id)return &t;return nullptr;}
    bool post(std::function<void()> action){
        auto task=std::make_unique<std::function<void()>>(std::move(action));
        if(!PostMessageW(window_,WM_ACTION,0,reinterpret_cast<LPARAM>(task.get())))return false;
        task.release();return true;
    }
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
        (void)old;
    }
    std::string security_text(){
        auto* t=current();if(!t)return {};refresh_security(*t);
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
        return utf8(msg);
    }
    static const char* trust_key(jaura::Trust trust){
        switch(trust){case jaura::Trust::Secure:return "secure";case jaura::Trust::Invalid:return "invalid";
        case jaura::Trust::Insecure:return "insecure";case jaura::Trust::Mixed:return "mixed";
        case jaura::Trust::Checking:return "checking";case jaura::Trust::Internal:return "internal";default:return "unavailable";}
    }
    static const char* trust_label(jaura::Trust trust){
        switch(trust){case jaura::Trust::Secure:return "Connection is secure";case jaura::Trust::Invalid:return "Certificate invalid";
        case jaura::Trust::Insecure:return "Not secure · HTTP";case jaura::Trust::Mixed:return "Mixed content";
        case jaura::Trust::Checking:return "Checking connection";case jaura::Trust::Internal:return "Local Jaura page";default:return "Connection not verified";}
    }
    void chrome_js(const std::string& code){
        if(chrome_&&chrome_ready_&&!chrome_closing_)chrome_->GetMainFrame()->ExecuteJavaScript(code,"jaura-chrome",0);
    }
    void sync(){
        auto* t=current();
        if(t){refresh_security(*t);std::wstring title=t->title+(t->private_mode?L" — Jaura Private":L" — Jaura");SetWindowTextW(window_,title.c_str());}
        if(!chrome_ready_||!chrome_||chrome_closing_||shutting_)return;
        auto d=CefDictionaryValue::Create();auto list=CefListValue::Create();size_t i=0;
        for(auto& tab:tabs_){auto r=CefDictionaryValue::Create();r->SetInt("id",tab.browser->GetIdentifier());r->SetString("title",utf8(tab.title));
            r->SetBool("active",&tab==t);r->SetBool("private",tab.private_mode);r->SetBool("loading",tab.loading);
            r->SetBool("internal",internal(tab.browser));list->SetDictionary(i++,r);}
        d->SetList("tabs",list);d->SetInt("activeId",t?t->browser->GetIdentifier():-1);
        auto url=t?(t->failed_url.empty()?(t->loading&&!t->pending_url.empty()?t->pending_url:t->url):t->failed_url):std::string();
        d->SetString("url",jaura::web_url(url)?url:"");d->SetBool("private",t&&t->private_mode);d->SetBool("web",jaura::web_url(url));
        d->SetBool("back",t&&t->browser->CanGoBack());d->SetBool("forward",t&&t->browser->CanGoForward());
        d->SetBool("loading",t&&(t->loading||t->request));auto trust=t?t->trust:jaura::Trust::Internal;
        d->SetString("trust",trust_key(trust));d->SetString("trustLabel",trust_label(trust));
        d->SetString("panel",panel_);d->SetString("promptTitle",prompt_title_);d->SetString("promptText",prompt_text_);
        if(panel_=="security")d->SetString("security",security_text());
        if(panel_=="cookies"&&t){auto ctx=t->browser->GetHost()->GetRequestContext();if(ctx){
            auto label=[](cef_content_setting_values_t v){return v==CEF_CONTENT_SETTING_VALUE_BLOCK?"Blocked":v==CEF_CONTENT_SETTING_VALUE_ALLOW?"Allowed":"Default";};
            d->SetString("cookieDefault",label(ctx->GetContentSetting(CefString(),CefString(),CEF_CONTENT_SETTING_TYPE_COOKIES)));
            if(jaura::web_url(url))d->SetString("cookieSite",label(ctx->GetContentSetting(url,url,CEF_CONTENT_SETTING_TYPE_COOKIES)));
        }}
        if(panel_=="history"){auto rows=CefListValue::Create();size_t n=0;if(t&&!t->private_mode)for(const auto& v:visits_){
            auto row=CefDictionaryValue::Create();row->SetString("url",v.url);row->SetString("title",v.title);row->SetString("when",v.when);rows->SetDictionary(n++,row);}d->SetList("history",rows);}
        if(panel_=="downloads"){auto rows=CefListValue::Create();size_t n=0;if(t)for(const auto& item:downloads_){if(item.private_mode!=t->private_mode)continue;
            auto row=CefDictionaryValue::Create();row->SetDouble("id",static_cast<double>(item.id));row->SetString("name",item.name);row->SetString("url",item.url.substr(0,8192));row->SetString("path",item.path);
            row->SetString("status",item.status);row->SetString("received",std::to_string(std::max<int64_t>(0,item.received)/1024)+" KB");row->SetInt("percent",item.percent);
            row->SetBool("active",download_callbacks_.count(item.id)!=0);row->SetBool("complete",item.status=="Complete");rows->SetDictionary(n++,row);}d->SetList("downloads",rows);}
        auto v=CefValue::Create();v->SetDictionary(d);auto json=CefWriteJSON(v,JSON_WRITER_DEFAULT).ToString();
        if(json!=last_state_){last_state_=json;chrome_js("window.jauraRender&&window.jauraRender("+json+");");}
    }
    void chrome_ready(){if(!chrome_ready_){trace("HTML chrome document ready");chrome_ready_=true;last_state_.clear();}sync();maybe_smoke();}
    void maybe_smoke(){if(smoke_&&chrome_ready_&&current()&&!smoke_started_){smoke_started_=true;trace("HTML DOM smoke started");chrome_js("window.jauraSmoke&&window.jauraSmoke();");}}
    void smoke_complete(){if(!smoke_||!smoke_started_||tabs_.size()!=1)return;
        smoke_ok_=true;std::ofstream f(std::filesystem::path(wide(smoke_file_)),std::ios::binary);f<<"HTML chrome bridge: address, home, add, history, downloads, security and close passed\n";f.close();shutdown();}
    void chrome_closed(){trace("HTML chrome closed");chrome_=nullptr;chrome_context_=nullptr;chrome_ready_=false;chrome_host_=nullptr;
        if(shutting_&&tabs_.empty())PostMessageW(window_,WM_FINISH_CLOSE,0,0);else if(!shutting_)shutdown();}
    bool close_host(CefRefPtr<CefBrowser> browser){
        HWND host=nullptr;
        if(chrome_&&browser->GetIdentifier()==chrome_->GetIdentifier())host=chrome_host_;
        else if(auto* tab=find(browser->GetIdentifier())){tab->closing=true;host=tab->host;}
        // Each CEF view is parented to its own host. CEF's default DoClose
        // sends WM_CLOSE to the shared top-level window, not the intended tab.
        // Destroy only this view's host after the callback returns.
        if(!host||!IsWindow(host))return false;
        trace("CEF DoClose: "+std::to_string(browser->GetIdentifier()));
        return PostMessageW(window_,WM_CLOSE_HOST,0,reinterpret_cast<LPARAM>(host))!=FALSE;
    }
    bool trusted_chrome(CefRefPtr<CefBrowser> b)const{return chrome_&&b&&b->GetIdentifier()==chrome_->GetIdentifier()&&!shutting_;}
    void open_panel(const std::string& name){
        if(prompt_callback_)respond(false);panel_=name;prompt_title_.clear();prompt_text_.clear();last_state_.clear();layout();sync();if(chrome_)chrome_->GetHost()->SetFocus(true);
    }
    void show_prompt(const std::string& kind,const std::string& title,const std::string& text,std::function<void(bool)> cb={}){
        if(prompt_callback_)respond(false);panel_=kind;prompt_title_=title;prompt_text_=text;prompt_callback_=std::move(cb);
        prompt_deadline_=std::chrono::steady_clock::now()+std::chrono::seconds(60);last_state_.clear();layout();sync();if(chrome_)chrome_->GetHost()->SetFocus(true);
    }
    void respond(bool yes){
        auto cb=std::move(prompt_callback_);prompt_callback_={};permission_tab_=-1;panel_.clear();prompt_title_.clear();prompt_text_.clear();last_state_.clear();
        layout();sync();if(cb)cb(yes);if(auto* t=current();t&&panel_.empty())t->browser->GetHost()->SetFocus(true);
    }
    void dismiss(){respond(false);}
    void site_info(){open_panel("security");}
    bool add(const std::string& url,bool private_mode=false){
        if(shutting_||!jau_fn_open_tab_allowed(static_cast<intptr_t>(tabs_.size()),sizeof(void*))){
            if(!shutting_)MessageBeep(MB_ICONWARNING);return false;}
        auto r=content_rect();CefWindowInfo info;
        HWND host=CreateWindowExW(0,L"STATIC",L"",WS_CHILD|WS_CLIPCHILDREN|WS_CLIPSIBLINGS,
                                  0,0,std::max(1L,r.right-r.left),std::max(1L,r.bottom-r.top),content_,nullptr,instance_,nullptr);
        if(!host)return false;
        info.SetAsChild(host,CefRect(0,0,std::max(1L,r.right-r.left),std::max(1L,r.bottom-r.top)));
        info.runtime_style=CEF_RUNTIME_STYLE_ALLOY;
        CefRefPtr<CefRequestContext> context=CefRequestContext::GetGlobalContext();
        if(private_mode){
            if(!private_context_){CefRequestContextSettings private_settings;private_settings.persist_session_cookies=false;private_context_=CefRequestContext::CreateContext(private_settings,nullptr);++private_epoch_;}
            context=private_context_;if(!context){DestroyWindow(host);return false;}
        }
        CefBrowserSettings settings;CefRefPtr<Client> client(new Client(private_mode,private_epoch_));
        auto browser=CefBrowserHost::CreateBrowserSync(info,client,url,settings,nullptr,context);
        if(!browser){DestroyWindow(host);return false;}
        Tab tab;tab.host=host;tab.browser=browser;tab.url=url;tab.private_mode=private_mode;tab.loading=browser->IsLoading();tabs_.push_back(std::move(tab));activate(tabs_.size()-1);return true;
    }
    void activate(size_t i){if(i>=tabs_.size())return;if(!panel_.empty())dismiss();active_=i;layout();if(auto* t=current())t->browser->GetHost()->SetFocus(true);sync();}
    void focus_address(){if(chrome_){chrome_->GetHost()->SetFocus(true);chrome_js("window.jauraFocus&&window.jauraFocus();");}}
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
        if(ctrl&&shift&&key=='N'){if(add(private_home_url(),true))focus_address();return true;}
        if(!ctrl)return false;
        switch(key){case 'L':if(!panel_.empty())dismiss();focus_address();return true;case 'T':if(add(current()&&current()->private_mode?private_home_url():home_url(),current()&&current()->private_mode))focus_address();return true;
        case 'H':open_manager(ID_HISTORY);return true;case 'J':open_manager(ID_DOWNLOADS);return true;
        case 'W':close_current();return true;case 'R':chrome_command("reload",{},0);return true;
        case VK_TAB:activate(static_cast<size_t>(jau_fn_next_tab(active_,tabs_.size(),shift)));return true;default:return false;}
    }
    void cancel(Tab& t){++t.serial;if(t.request){auto req=t.request;t.request=nullptr;req->Cancel();}}
    void load(Tab& t,const std::string& url){
        cancel(t);t.failed_url.clear();t.error_page.clear();t.cert_error=0;t.net_error=0;t.failed_cert=nullptr;
        t.pending_url=url;t.loading=true;t.trust=jaura::Trust::Checking;
        if(&t==current())sync();
        t.browser->GetMainFrame()->LoadURL(url);if(&t==current())t.browser->GetHost()->SetFocus(true);
    }
    void go(const std::string& input){
        auto* t=current();if(!t||t->closing)return;
        auto dest=jaura::resolve(input);
        switch(dest.kind){
        case jaura::Destination::Empty:home();break;
        case jaura::Destination::Web:load(*t,dest.value);break;
        case jaura::Destination::Search:search(*t,dest.value);break;
        default:show_prompt("notice","Unsupported address","Enter a valid HTTP or HTTPS address, or a search phrase.");break;
        }
    }
    void home(){if(auto* t=current())load(*t,t->private_mode?private_home_url():home_url());}
    void reload(){if(auto* t=current()){cancel(*t);if(t->loading)t->browser->StopLoad();else if(!t->failed_url.empty()){auto url=t->failed_url;load(*t,url);}else t->browser->Reload();}}
    void search(Tab& t,const std::string& query){
        if(apiKey_.empty()||apiCx_.empty()){load(t,jaura::google(query));return;}
        cancel(t);
        auto r=CefRequest::Create();
        r->SetURL("https://customsearch.googleapis.com/customsearch/v1?cx="+jaura::encode(apiCx_)+"&q="+jaura::encode(query));
        r->SetMethod("GET");r->SetHeaderByName("X-Goog-Api-Key",apiKey_,true);
        r->SetFlags(UR_FLAG_SKIP_CACHE|UR_FLAG_STOP_ON_REDIRECT);
        CefRefPtr<SearchRequest> client(new SearchRequest(t.browser->GetIdentifier(),t.serial,query,t.browser->GetMainFrame()->GetURL().ToString()));
        t.request=CefURLRequest::Create(r,client,t.browser->GetHost()->GetRequestContext());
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
</style><header><div class="top"><div class="brand">Jaura)" + std::string(lucide::compass) + R"(</div><form action="https://www.google.com/search" method="get" role="search"><input aria-label="جست‌وجو" name="q" maxlength="2000" required value=")";
        page+=jaura::html(query);
        page+=R"("><button aria-label="جست‌وجو">)" + std::string(lucide::search) + R"(</button></form></div><div class="nav">وب</div></header><main><p class="meta">نتایج وب · Google Programmable Search</p>)";
        size_t count=0;if(items)for(size_t i=0;i<items->GetSize()&&i<10;++i){
            auto item=items->GetDictionary(i);if(!item)continue;auto link=item->GetString("link").ToString();
            CefURLParts parts;if(!jaura::web_url(link)||!CefParseURL(link,parts))continue;
            auto host=CefString(&parts.host).ToString();if(host.empty())continue;
            page+=R"(<article><div class="source"><span class="earth">)" + std::string(lucide::globe) + R"(</span><div><div class="host">)";
            page+=jaura::html(host)+"</div><div class=path>"+jaura::html(link)+"</div></div></div><a href=\""+jaura::html(link)+"\">"+jaura::html(item->GetString("title").ToString())+"</a><p>"+jaura::html(item->GetString("snippet").ToString())+"</p></article>";++count;
        }
        if(!count)page+="<h2>نتیجه‌ای یافت نشد.</h2><p>عبارت دیگری را امتحان کنید.</p>";
        page+="<a class=more href=\""+jaura::html(jaura::google(query)+"&source=jaura")+"\">نتایج بیشتر در گوگل</a></main></html>";
        if(!t->private_mode){jaura::remember_visit(visits_,{jaura::google(query),query,now()},false);save_history();}
        t->search_page=data_page(page);load(*t,t->search_page);
    }
    void close_current(){if(auto* t=current()){if(t->closing)return;cancel(*t);t->browser->GetHost()->CloseBrowser(false);}}
    void closed(int id){
        trace("content closed: "+std::to_string(id));
        auto it=std::find_if(tabs_.begin(),tabs_.end(),[&](const Tab& t){return t.browser->GetIdentifier()==id;});
        if(it==tabs_.end())return;
        size_t index=static_cast<size_t>(it-tabs_.begin());if(permission_tab_==id&&prompt_callback_)respond(false);cancel(*it);tabs_.erase(it);
        if(private_context_&&std::none_of(tabs_.begin(),tabs_.end(),[](const Tab& t){return t.private_mode;})){
            for(const auto& d:downloads_)if(d.private_mode)download_callbacks_.erase(d.id);
            jaura::discard_private(downloads_);private_downloads_.clear();private_context_=nullptr;++private_epoch_;
        }
        if(tabs_.empty()){if(!shutting_)shutdown();else close_chrome();return;}
        if(index<active_)--active_;else if(index==active_)active_=static_cast<size_t>(jau_fn_tab_after_close(index,tabs_.size()));
        if(!shutting_){activate(active_);}
    }
    void shutdown(){
        if(shutting_)return;shutting_=true;if(prompt_callback_){auto cb=std::move(prompt_callback_);prompt_callback_={};cb(false);}
        if(tabs_.empty()){close_chrome();return;}
        std::vector<CefRefPtr<CefBrowser>> list;
        for(auto& t:tabs_){t.closing=true;cancel(t);list.push_back(t.browser);}
        for(auto& b:list)b->GetHost()->CloseBrowser(true);
    }
    void close_chrome(){if(chrome_&&!chrome_closing_){chrome_closing_=true;chrome_->GetHost()->CloseBrowser(true);}else if(!chrome_)PostMessageW(window_,WM_FINISH_CLOSE,0,0);}
    void address(int id,const std::string& value){if(auto* t=find(id)){
        t->url=value;t->pending_url=value;
        if(internal(t->browser)&&t->browser->GetHost()->HasDevTools())t->browser->GetHost()->CloseDevTools();
        if(t==current())sync();
    }}
    bool before_browse(int id,const std::string& url,bool gesture){
        auto* t=find(id);if(!t)return false;
        constexpr char home_prefix[]="https://jaura.invalid/home/";
        if(url.rfind(home_prefix,0)==0){
            if(t->url==home_url()||t->url==private_home_url()){
                auto action=url.substr(sizeof(home_prefix)-1);
                if(action=="history"||action=="downloads"||action=="private"||action=="cookies")
                    post([this,id,action]{if(auto* tab=find(id);tab&&tab==current()&&(tab->url==home_url()||tab->url==private_home_url()))chrome_command(action,"",0);});
            }
            return true;
        }
        if(gesture&&!apiKey_.empty()&&!apiCx_.empty()&&(t->url==home_url()||t->url==private_home_url()||(!t->search_page.empty()&&t->url==t->search_page))){
            constexpr char prefix[]="https://www.google.com/search?q=";
            if(url.rfind(prefix,0)==0){
                auto q=url.substr(sizeof(prefix)-1);q=q.substr(0,q.find('&'));
                auto query=CefURIDecode(q,true,static_cast<cef_uri_unescape_rule_t>(UU_NORMAL|UU_SPACES|UU_PATH_SEPARATORS|UU_URL_SPECIAL_CHARS_EXCEPT_PATH_SEPARATORS|UU_REPLACE_PLUS_WITH_SPACE)).ToString();
                if(url.find("&source=jaura")==std::string::npos&&!query.empty()&&query.size()<=8192){return post([this,id,query]{if(auto* tab=find(id);tab&&!tab->closing)search(*tab,query);});}
            }
        }
        if(permission_tab_==id&&prompt_callback_)respond(false);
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
        std::string page=R"(<html lang="en"><meta charset="utf-8"><meta name="viewport" content="width=device-width"><meta http-equiv="Content-Security-Policy" content="default-src 'none'; style-src 'unsafe-inline'; base-uri 'none'"><title>Jaura · Connection error</title><style>body{margin:0;background:#fff;color:#20242a;font:16px 'Segoe UI',sans-serif}main{max-width:560px;margin:12vh auto;padding:24px}svg{color:#b43e31;width:60px;height:60px}h1{font-size:30px;font-weight:600;letter-spacing:-.7px}p{line-height:1.6;color:#5e6671}.url{overflow-wrap:anywhere;font-size:13px;background:#f4f6f8;padding:12px;border-radius:8px}a{display:inline-block;padding:11px 20px;text-decoration:none;background:#2459b4;color:white;border-radius:8px;font-weight:600}small{display:block;color:#737b85;margin:24px 0}</style><main>)" + std::string(lucide::triangle_alert) + R"(<h1>)";
        page+=explanation.heading;page+="</h1><p>";page+=explanation.advice;
        page+="</p><p class=url>"+jaura::html(url)+"</p><small>JAURA · Network error "+std::to_string(code)+"</small><a href=\""+jaura::html(url)+"\">Try again</a></main></html>";
        t->error_page=data_page(page);auto error=t->error_page;auto nav=t->navigation;
        if(t==current())sync();
        post([this,id,error,nav]{auto* tab=find(id);if(tab&&!tab->closing&&tab->navigation==nav&&tab->error_page==error)tab->browser->GetMainFrame()->LoadURL(error);});
    }
    void permission(int id,unsigned requested_navigation,const std::string& origin,const std::wstring& names,std::function<void(bool)> cb){
        auto* t=find(id);CefURLParts parts;
        if(!t||t!=current()||t->closing||shutting_||prompt_callback_||t->navigation!=requested_navigation||!t->failed_url.empty()||jaura::lower(t->url).rfind("https://",0)!=0||
            !CefParseURL(origin,parts)||CefString(&parts.scheme).ToString()!="https"){cb(false);return;}
        auto host=CefString(&parts.host).ToString(),port=CefString(&parts.port).ToString();
        if(host.empty()){cb(false);return;}
        permission_tab_=id;permission_navigation_=requested_navigation;
        show_prompt("permission","Site permission","https://"+host+(port.empty()?"":":"+port)+" requests:\n\n"+utf8(names)+"\nOnly allow if you trust this site.",
            [this,id,requested_navigation,cb=std::move(cb)](bool yes){auto* tab=find(id);cb(yes&&tab&&tab==current()&&!tab->closing&&!shutting_&&tab->navigation==requested_navigation);});
    }
    static std::string now(){
        std::time_t value=std::time(nullptr);std::tm tm{};char text[32]{};
        if(gmtime_s(&tm,&value)==0)std::strftime(text,sizeof(text),"%Y-%m-%d %H:%M UTC",&tm);
        return text;
    }
    CefRefPtr<CefListValue> read_list(const wchar_t* name){
        if(store_dir_.empty())return nullptr;
        auto path=store_dir_/name;std::error_code ec;
        auto size=std::filesystem::file_size(path,ec);
        if(ec||size>8*1024*1024)return nullptr;
        std::ifstream input(path,std::ios::binary);
        std::string json((std::istreambuf_iterator<char>(input)),std::istreambuf_iterator<char>());
        auto value=CefParseJSON(json,JSON_PARSER_RFC);
        return value&&value->GetType()==VTYPE_LIST?value->GetList():nullptr;
    }
    void write_list(const wchar_t* name,CefRefPtr<CefListValue> list){
        if(store_dir_.empty()||smoke_)return;
        auto value=CefValue::Create();value->SetList(list);
        auto json=CefWriteJSON(value,JSON_WRITER_DEFAULT).ToString();
        auto path=store_dir_/name;auto temp=path;temp+=L".tmp";
        std::ofstream output(temp,std::ios::binary|std::ios::trunc);
        if(!output)return;output.write(json.data(),static_cast<std::streamsize>(json.size()));output.close();
        if(output)MoveFileExW(temp.c_str(),path.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH);
    }
    void read_profile(){
        if(smoke_)return;
        auto local=env("LOCALAPPDATA");if(local.empty())return;
        store_dir_=std::filesystem::path(wide(local))/L"Jaura"/L"Profile";
        std::error_code ec;std::filesystem::create_directories(store_dir_,ec);if(ec){store_dir_.clear();return;}
        if(auto list=read_list(L"jaura-history.json")){
            for(size_t i=0;i<list->GetSize()&&i<500;++i){
                auto row=list->GetDictionary(i);if(!row)continue;
                auto url=row->GetString("url").ToString();if(!jaura::web_url(url))continue;
                visits_.push_back({url,row->GetString("title").ToString(),row->GetString("when").ToString()});
            }
        }
        if(auto list=read_list(L"jaura-downloads.json")){
            for(size_t i=0;i<list->GetSize()&&i<500;++i){
                auto row=list->GetDictionary(i);if(!row)continue;
                jaura::DownloadRecord d;d.id=next_download_id_++;
                d.name=row->GetString("name").ToString();d.url=row->GetString("url").ToString();
                d.path=row->GetString("path").ToString();d.status=row->GetString("status").ToString();
                d.when=row->GetString("when").ToString();d.percent=row->GetInt("percent");
                d.received=static_cast<int64_t>(row->GetDouble("received"));d.total=static_cast<int64_t>(row->GetDouble("total"));
                if(jaura::download_active(d))d.status="Interrupted";
                downloads_.push_back(std::move(d));
            }
        }
    }
    void save_history(){
        auto list=CefListValue::Create();size_t i=0;
        for(const auto& v:visits_){auto d=CefDictionaryValue::Create();
            d->SetString("url",v.url);d->SetString("title",v.title);d->SetString("when",v.when);list->SetDictionary(i++,d);}
        write_list(L"jaura-history.json",list);
    }
    void save_downloads(){
        auto list=CefListValue::Create();size_t i=0;
        for(const auto& r:downloads_){if(!jaura::persist_download(r))continue;if(i>=500)break;
            auto d=CefDictionaryValue::Create();d->SetString("name",r.name);d->SetString("url",r.url);
            d->SetString("path",r.path);d->SetString("status",r.status);d->SetString("when",r.when);
            d->SetInt("percent",r.percent);d->SetDouble("received",static_cast<double>(r.received));
            d->SetDouble("total",static_cast<double>(r.total));list->SetDictionary(i++,d);}
        write_list(L"jaura-downloads.json",list);
    }
    void record_visit(int id,const std::string& url,int code){
        auto* t=find(id);if(!t||t->private_mode||!t->failed_url.empty()||!jaura::web_url(url)||url.size()>8192||code<100)return;
        CefURLParts parts;if(!CefParseURL(url,parts)||!CefString(&parts.username).empty()||!CefString(&parts.password).empty())return;
        jaura::remember_visit(visits_,{url,utf8(t->title),now()},false);save_history();
    }
    void update_download(CefRefPtr<CefDownloadItem> item,bool private_mode,uint64_t epoch,const std::string& suggested,CefRefPtr<CefDownloadItemCallback> callback){
        if(private_mode&&(!private_context_||epoch!=private_epoch_))return;
        auto& ids=private_mode?private_downloads_:regular_downloads_;
        auto c=id_for_download(ids,item->GetId(),private_mode);
        auto it=std::find_if(downloads_.begin(),downloads_.end(),[c](const auto& d){return d.id==c;});
        if(it==downloads_.end())return;
        auto& d=*it;std::string old=d.status;
        auto name=suggested.empty()?item->GetSuggestedFileName().ToString():suggested;
        if(!name.empty())d.name=name;
        d.url=item->GetURL().ToString();auto path=item->GetFullPath().ToString();if(!path.empty())d.path=path;
        d.percent=item->GetPercentComplete();d.received=item->GetReceivedBytes();d.total=item->GetTotalBytes();
        d.status=item->IsComplete()?"Complete":item->IsCanceled()?"Cancelled":item->IsInterrupted()?"Interrupted":item->IsInProgress()?"Downloading":"Waiting";
        if(callback&&jaura::download_active(d))download_callbacks_[c]=callback;
        else if(!jaura::download_active(d))download_callbacks_.erase(c);
        if(!private_mode&&(old!=d.status||!suggested.empty()))save_downloads();
        if(panel_=="downloads")sync();
    }
    uint64_t id_for_download(std::unordered_map<uint32_t,uint64_t>& ids,uint32_t cefid,bool private_mode){
        auto found=ids.find(cefid);if(found!=ids.end())return found->second;
        auto id=next_download_id_++;ids.emplace(cefid,id);
        jaura::DownloadRecord d;d.id=id;d.cef_id=cefid;d.private_mode=private_mode;d.name="Download";d.when=now();
        downloads_.insert(downloads_.begin(),std::move(d));return id;
    }
    void download_prompt(int source_id,const std::string& suggested,CefRefPtr<CefBeforeDownloadCallback> callback){
        if(!find(source_id)||shutting_||prompt_callback_)return;
        auto name=std::filesystem::path(wide(suggested)).filename().wstring();
        if(name.empty()||name==L"."||name==L"..")name=L"download";
        for(auto& c:name)if(c<32||c==L'<'||c==L'>'||c==L':'||c==L'"'||c==L'/'||c==L'\\'||c==L'|'||c==L'?'||c==L'*')c=L'_';
        while(!name.empty()&&(name.back()==L'.'||name.back()==L' '))name.pop_back();
        if(name.empty())name=L"download";
        if(name.size()>160)name.resize(160);
        PWSTR folder=nullptr;std::filesystem::path path;
        if(SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Downloads,KF_FLAG_CREATE,nullptr,&folder))&&folder){path=folder;CoTaskMemFree(folder);}
        else if(folder)CoTaskMemFree(folder);
        if(!path.empty()){
            auto file=std::filesystem::path(name);auto candidate=path/file;std::error_code ec;
            for(unsigned n=1;std::filesystem::exists(candidate,ec)&&n<=1000;++n)candidate=path/(file.stem().wstring()+L" ("+std::to_wstring(n)+L")"+file.extension().wstring());
            if(ec||std::filesystem::exists(candidate,ec))path.clear();else path=candidate;
        }
        // Never overwrite an existing file without the OS file chooser.
        download_choose_=false;
        show_prompt("download-save","Save download?",utf8(name)+"\n\n"+(path.empty()?"Choose where to save this file.":"Destination: "+utf8(path.wstring())),
            [this,callback,path](bool yes){
                if(!yes)return;
                std::error_code ec;
                if(download_choose_||path.empty()||std::filesystem::exists(path,ec)||ec)callback->Continue(CefString(),true);
                else callback->Continue(path.wstring(),false);
                download_choose_=false;
            });
    }
    void open_manager(int kind){open_panel(kind==ID_HISTORY?"history":"downloads");}
    void chrome_command(const std::string& cmd,const std::string& value,uint64_t id){
        if(shutting_)return;
        trace("HTML command: "+cmd);
        if(cmd=="ready"){last_state_.clear();chrome_ready();return;}if(cmd=="smoke-complete"){smoke_complete();return;}
        if(cmd=="respond"){if(prompt_callback_){download_choose_=panel_=="download-save"&&value=="choose";respond(value=="yes"||download_choose_);}return;}if(cmd=="dismiss"){dismiss();return;}
        if(cmd=="minimize"){ShowWindow(window_,SW_MINIMIZE);return;}if(cmd=="maximize"){ShowWindow(window_,IsZoomed(window_)?SW_RESTORE:SW_MAXIMIZE);return;}
        if(cmd=="exit"){shutdown();return;}
        if(cmd=="drag"){if(GetKeyState(VK_LBUTTON)&0x8000){ReleaseCapture();POINT pt{};GetCursorPos(&pt);SendMessageW(window_,WM_NCLBUTTONDOWN,HTCAPTION,MAKELPARAM(pt.x,pt.y));}return;}
        if(cmd=="activate"||cmd=="close-tab"){
            for(size_t i=0;i<tabs_.size();++i)if(static_cast<uint64_t>(tabs_[i].browser->GetIdentifier())==id){if(cmd=="activate")activate(i);else{auto& tab=tabs_[i];if(permission_tab_==tab.browser->GetIdentifier())dismiss();cancel(tab);tab.browser->GetHost()->CloseBrowser(false);}break;}return;
        }
        if(cmd=="add"||cmd=="private"){bool priv=cmd=="private"||(current()&&current()->private_mode);if(add(priv?private_home_url():home_url(),priv))focus_address();return;}
        if(cmd=="history"||cmd=="downloads"||cmd=="cookies"||cmd=="menu"||cmd=="security"){open_panel(cmd);return;}
        if(cmd=="refresh-panel"){last_state_.clear();sync();return;}
        auto* t=current();if(!t)return;
        if(cmd=="clear-history"||cmd=="clear-downloads"){
            if((cmd=="clear-history"&&panel_!="history")||(cmd=="clear-downloads"&&panel_!="downloads"))return;
            bool priv=t->private_mode;int bid=t->browser->GetIdentifier();bool history=cmd=="clear-history";if(history&&priv)return;
            show_prompt("confirm",history?"Clear browsing history?":"Clear finished downloads?",history?"Your regular browsing history will be deleted from this device.":"Files saved on your device will not be deleted.",
                [this,bid,priv,history](bool yes){if(!yes)return;auto* tab=find(bid);if(!tab||tab!=current()||tab->private_mode!=priv)return;
                if(history){visits_.clear();save_history();}else{downloads_.erase(std::remove_if(downloads_.begin(),downloads_.end(),[priv](const auto& d){return d.private_mode==priv&&!jaura::download_active(d);}),downloads_.end());if(!priv)save_downloads();}open_panel(history?"history":"downloads");});return;
        }
        if(cmd.rfind("download-",0)==0&&panel_=="downloads"){
            auto it=std::find_if(downloads_.begin(),downloads_.end(),[&](const auto& d){return d.id==id&&d.private_mode==t->private_mode;});if(it==downloads_.end())return;
            if(cmd=="download-folder"&&it->status=="Complete"&&!it->path.empty()){
                auto file=wide(it->path);PIDLIST_ABSOLUTE pidl=ILCreateFromPathW(file.c_str());
                if(pidl){SHOpenFolderAndSelectItems(pidl,0,nullptr,0);ILFree(pidl);}else show_prompt("notice","File not found","The downloaded file could not be found.");return;
            }
            auto cb=download_callbacks_.find(id);if(cb==download_callbacks_.end())return;auto callback=cb->second;
            if(cmd=="download-pause")callback->Pause();else if(cmd=="download-resume")callback->Resume();else if(cmd=="download-cancel")callback->Cancel();sync();return;
        }
        if(cmd.rfind("cookie-",0)==0&&panel_=="cookies"){
            auto context=t->browser->GetHost()->GetRequestContext();if(!context)return;bool priv=t->private_mode;auto url=t->url;
            if(cmd=="cookie-clear"){int bid=t->browser->GetIdentifier();show_prompt("confirm","Clear cookies?","This profile’s cookies will be deleted. You may be signed out.",
                [this,bid,context](bool yes){if(!yes||!find(bid)||find(bid)!=current())return;auto cookies=context->GetCookieManager(nullptr);if(cookies)cookies->DeleteCookies(CefString(),CefString(),nullptr);open_panel("cookies");});return;}
            if((cmd=="cookie-allow"||cmd=="cookie-block")&&!priv)context->SetContentSetting(CefString(),CefString(),CEF_CONTENT_SETTING_TYPE_COOKIES,cmd=="cookie-allow"?CEF_CONTENT_SETTING_VALUE_ALLOW:CEF_CONTENT_SETTING_VALUE_BLOCK);
            else if((cmd=="cookie-site-allow"||cmd=="cookie-site-block")&&jaura::web_url(url))context->SetContentSetting(url,url,CEF_CONTENT_SETTING_TYPE_COOKIES,cmd=="cookie-site-allow"?CEF_CONTENT_SETTING_VALUE_ALLOW:CEF_CONTENT_SETTING_VALUE_BLOCK);
            sync();return;
        }
        if(cmd=="visit"){if(panel_!="history"||t->private_mode||!jaura::web_url(value)||std::none_of(visits_.begin(),visits_.end(),[&](const auto& v){return v.url==value;}))return;dismiss();go(value);return;}
        if(cmd=="go"||cmd=="back"||cmd=="forward"||cmd=="reload"||cmd=="home"||cmd=="devtools"){
            if(!panel_.empty())dismiss();
            if(cmd=="go")go(value);else if(cmd=="back"&&t->browser->CanGoBack())t->browser->GoBack();else if(cmd=="forward"&&t->browser->CanGoForward())t->browser->GoForward();
            else if(cmd=="reload")reload();else if(cmd=="home")home();else if(cmd=="devtools")devtools();sync();
        }
    }
    void title(int id,const std::wstring& title){
        if(auto* t=find(id)){t->title=title.empty()?L"زبانه جدید":title.substr(0,200);sync();

        }
    }
    void loading(int id,bool value){if(auto* t=find(id)){t->loading=value;if(!value)t->pending_url=t->url;sync();}}
};
void ChromeClient::OnAfterCreated(CefRefPtr<CefBrowser> b){if(shell)shell->chrome_created(b);}
void ChromeClient::OnLoadEnd(CefRefPtr<CefBrowser> b,CefRefPtr<CefFrame> f,int){
    if(shell&&f->IsMain())shell->post([b]{if(shell&&shell->trusted_chrome(b))shell->chrome_ready();});
}
bool ChromeClient::DoClose(CefRefPtr<CefBrowser> b){return shell&&shell->close_host(b);}
void ChromeClient::OnBeforeClose(CefRefPtr<CefBrowser>){if(shell)shell->chrome_closed();}
bool ChromeClient::OnPreKeyEvent(CefRefPtr<CefBrowser>,const CefKeyEvent& e,CefEventHandle,bool*){
    return shell&&e.type==KEYEVENT_RAWKEYDOWN&&shell->shortcut(e.windows_key_code,(e.modifiers&EVENTFLAG_CONTROL_DOWN)!=0,(e.modifiers&EVENTFLAG_SHIFT_DOWN)!=0);
}
bool ChromeClient::OnProcessMessageReceived(CefRefPtr<CefBrowser> b,CefRefPtr<CefFrame> f,CefProcessId source,CefRefPtr<CefProcessMessage> message){
    if(message->GetName().ToString()!="Jaura.Chrome.Command")return false;
    if(!shell||!shell->trusted_chrome(b)||source!=PID_RENDERER||!f||!f->IsMain()||f->GetURL().ToString()!=chrome_url())return true;
    auto args=message->GetArgumentList();if(!args||args->GetSize()!=1||args->GetType(0)!=VTYPE_STRING)return true;
    auto payload=args->GetString(0).ToString();if(payload.size()>16384)return true;
    auto json=CefParseJSON(payload,JSON_PARSER_RFC);if(!json||json->GetType()!=VTYPE_DICTIONARY)return true;
    auto d=json->GetDictionary();auto cmd=d->GetString("command").ToString();auto val=d->GetString("value").ToString();
    if(cmd.size()>64||val.size()>8192)return true;
    auto num=d->GetType("id")==VTYPE_INT?static_cast<double>(d->GetInt("id")):d->GetDouble("id");
    uint64_t id=num>=0&&num<=9007199254740991.0?static_cast<uint64_t>(num):0;
    shell->post([b,cmd,val,id]{if(shell&&shell->trusted_chrome(b))shell->chrome_command(cmd,val,id);});return true;
}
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
        if(shell)shell->permission(id,nav,source,names,[mask,callback](bool allow){if(allow)callback->Continue(mask);else callback->Cancel();});else callback->Cancel();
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
        if(shell)shell->permission(id,nav,source,names,[self,prompt_id,callback](bool allow){if(self->pending_prompts_.erase(prompt_id))callback->Continue(allow?CEF_PERMISSION_RESULT_ACCEPT:CEF_PERMISSION_RESULT_DENY);});else if(self->pending_prompts_.erase(prompt_id))callback->Continue(CEF_PERMISSION_RESULT_DENY);
    })){pending_prompts_.erase(prompt_id);callback->Continue(CEF_PERMISSION_RESULT_DENY);}
    return true;
}
void Client::OnDismissPermissionPrompt(CefRefPtr<CefBrowser>,uint64_t id,cef_permission_request_result_t){pending_prompts_.erase(id);}
void Client::OnLoadEnd(CefRefPtr<CefBrowser> b,CefRefPtr<CefFrame> f,int code){
    if(shell&&f->IsMain())shell->record_visit(b->GetIdentifier(),f->GetURL().ToString(),code);
}
bool Client::OnBeforeDownload(CefRefPtr<CefBrowser> browser,CefRefPtr<CefDownloadItem> item,const CefString& suggested,CefRefPtr<CefBeforeDownloadCallback> cb){
    if(shell&&item&&item->IsValid()){
        shell->update_download(item,private_mode_,private_epoch_,suggested.ToString(),nullptr);
        auto id=browser->GetIdentifier();auto name=suggested.ToString();
        shell->post([id,name,cb]{if(shell)shell->download_prompt(id,name,cb);});
    }
    return true;
}
void Client::OnDownloadUpdated(CefRefPtr<CefBrowser>,CefRefPtr<CefDownloadItem> item,CefRefPtr<CefDownloadItemCallback> cb){
    if(shell&&item&&item->IsValid())shell->update_download(item,private_mode_,private_epoch_,{},cb);
}
bool Client::DoClose(CefRefPtr<CefBrowser> b){return shell&&shell->close_host(b);}
void Client::OnBeforeClose(CefRefPtr<CefBrowser> b){if(shell)shell->closed(b->GetIdentifier());}
void Client::OnAddressChange(CefRefPtr<CefBrowser> b,CefRefPtr<CefFrame> f,const CefString& url){if(shell&&f->IsMain())shell->address(b->GetIdentifier(),url.ToString());}
void Client::OnTitleChange(CefRefPtr<CefBrowser> b,const CefString& title){if(shell)shell->title(b->GetIdentifier(),title.ToWString());}
void Client::OnLoadingStateChange(CefRefPtr<CefBrowser> b,bool loading,bool,bool){if(shell)shell->loading(b->GetIdentifier(),loading);}
bool Client::OnPreKeyEvent(CefRefPtr<CefBrowser>,const CefKeyEvent& e,CefEventHandle,bool*){
    return shell&&e.type==KEYEVENT_RAWKEYDOWN&&shell->shortcut(e.windows_key_code,(e.modifiers&EVENTFLAG_CONTROL_DOWN)!=0,(e.modifiers&EVENTFLAG_SHIFT_DOWN)!=0);
}
bool Client::OnBeforePopup(CefRefPtr<CefBrowser>,CefRefPtr<CefFrame>,int,const CefString& url,const CefString&,cef_window_open_disposition_t,bool gesture,const CefPopupFeatures&,CefWindowInfo&,CefRefPtr<CefClient>&,CefBrowserSettings&,CefRefPtr<CefDictionaryValue>&,bool*){
    if(shell&&gesture&&jaura::web_url(url.ToString())){
        auto copy=std::make_unique<std::string>(url.ToString());if(PostMessageW(shell->hwnd(),WM_NEW_TAB,private_mode_?1:0,reinterpret_cast<LPARAM>(copy.get())))copy.release();
    }
    return true;
}
void SearchRequest::OnRequestComplete(CefRefPtr<CefURLRequest> request){
    auto response=request->GetResponse();
    if(shell)shell->search_complete(id_,serial_,origin_,query_,body_,request->GetRequestStatus()==UR_SUCCESS&&response&&response->GetStatus()==200);
}

class App final:public CefApp,public CefBrowserProcessHandler,public CefRenderProcessHandler {
    std::unordered_set<int> trusted_chrome_browsers_;
    HINSTANCE instance_;bool smoke_;std::string smoke_file_;std::unique_ptr<Shell> owned_;
public:
    App(HINSTANCE i,bool smoke,std::string file):instance_(i),smoke_(smoke),smoke_file_(std::move(file)){}
    CefRefPtr<CefBrowserProcessHandler> GetBrowserProcessHandler() override{return this;}
    CefRefPtr<CefRenderProcessHandler> GetRenderProcessHandler() override{return this;}
    void OnBrowserCreated(CefRefPtr<CefBrowser> browser,CefRefPtr<CefDictionaryValue> extra) override{
        if(extra&&extra->GetBool("jaura_trusted_chrome"))trusted_chrome_browsers_.insert(browser->GetIdentifier());
    }
    void OnBrowserDestroyed(CefRefPtr<CefBrowser> browser) override{trusted_chrome_browsers_.erase(browser->GetIdentifier());}
    void OnContextCreated(CefRefPtr<CefBrowser> browser,CefRefPtr<CefFrame> frame,CefRefPtr<CefV8Context> context) override{
        if(frame->IsMain()&&trusted_chrome_browsers_.count(browser->GetIdentifier())){
            auto bridge=CefV8Value::CreateFunction("jauraCommand",new ChromeBridge);
            context->GetGlobal()->SetValue("jauraCommand",bridge,V8_PROPERTY_ATTRIBUTE_READONLY);
        }
    }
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
    CefRefPtr<App> child_app(new App(instance,false,{}));
    int code=CefExecuteProcess(args,child_app,sandbox_info);if(code>=0)return code;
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

