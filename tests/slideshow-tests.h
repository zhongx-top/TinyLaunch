#include <wrl/implements.h>
#include <shlwapi.h>
#pragma comment(lib,"shlwapi.lib")

// No method writes to the user's Windows wallpaper configuration.
class TestDesktop final : public Microsoft::WRL::RuntimeClass<
    Microsoft::WRL::RuntimeClassFlags<Microsoft::WRL::ClassicCom>,IDesktopWallpaper> {
public:
    Microsoft::WRL::ComPtr<IShellItemArray> source;
    std::wstring current[2],saved[2];
    UINT interval=0;
    DESKTOP_SLIDESHOW_OPTIONS shuffle{};
    HRESULT STDMETHODCALLTYPE GetStatus(DESKTOP_SLIDESHOW_STATE* result) override {
        *result=source?DSS_SLIDESHOW:DESKTOP_SLIDESHOW_STATE{}; return S_OK;
    }
    HRESULT STDMETHODCALLTYPE SetSlideshow(IShellItemArray* setting) override { source=setting; return S_OK; }
    HRESULT STDMETHODCALLTYPE GetSlideshow(IShellItemArray** result) override { return source.CopyTo(result); }
    HRESULT STDMETHODCALLTYPE SetSlideshowOptions(DESKTOP_SLIDESHOW_OPTIONS setting,UINT tick) override {
        shuffle=setting; interval=tick; return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetSlideshowOptions(DESKTOP_SLIDESHOW_OPTIONS* setting,UINT* tick) override {
        *setting=shuffle; *tick=interval; return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetMonitorDevicePathCount(UINT* count) override { *count=2; return S_OK; }
    HRESULT STDMETHODCALLTYPE GetMonitorDevicePathAt(UINT index,LPWSTR* id) override { return SHStrDupW(index?L"B":L"A",id); }
    HRESULT STDMETHODCALLTYPE GetMonitorRECT(LPCWSTR,RECT* area) override { *area={0,0,1280,720}; return S_OK; }
    HRESULT STDMETHODCALLTYPE GetWallpaper(LPCWSTR id,LPWSTR* result) override {
        return source?SHStrDupW(current[*id-L'A'].c_str(),result):E_FAIL;
    }
    HRESULT STDMETHODCALLTYPE SetWallpaper(LPCWSTR id,LPCWSTR path) override {
        source.Reset(); saved[*id-L'A']=path; return S_OK;
    }
    HRESULT STDMETHODCALLTYPE SetBackgroundColor(COLORREF) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE GetBackgroundColor(COLORREF*) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE SetPosition(DESKTOP_WALLPAPER_POSITION) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE GetPosition(DESKTOP_WALLPAPER_POSITION*) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE AdvanceSlideshow(LPCWSTR,DESKTOP_SLIDESHOW_DIRECTION) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE Enable(BOOL) override { return E_NOTIMPL; }
};
inline INT_PTR CALLBACK ApplyTestDialog(HWND h,UINT msg,WPARAM wp,LPARAM lp) {
    auto result=slideshow::Dialog::Proc(h,msg,wp,lp);
    if(msg==WM_INITDIALOG) {
        SendDlgItemMessageW(h,IDC_SLIDE_INTERVAL,CB_SETCURSEL,2,0);
        CheckDlgButton(h,IDC_SLIDE_SHUFFLE,BST_CHECKED);
        PostMessageW(h,WM_COMMAND,IDOK,0);
    }
    return result;
}
inline bool TestSlideActions(const std::wstring& folder,const std::wstring& first,const std::wstring& second) {
    auto fake=Microsoft::WRL::Make<TestDesktop>();
    slideshow::Dialog dialog{fake.Get(),folder};
    if(DialogBoxParamW(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(IDD_SLIDESHOW),nullptr,
        ApplyTestDialog,(LPARAM)&dialog)!=IDOK) return false;
    if(fake->interval!=1800000 || fake->shuffle!=DSO_SHUFFLEIMAGES ||
        slideshow::CurrentFolder(fake.Get())!=folder) return false;
    fake->current[0]=first;
    if(slideshow::Freeze(fake.Get()) || !fake->saved[0].empty()) return false;
    fake->current[1]=second;
    return slideshow::Freeze(fake.Get()) && fake->saved[0]==first && fake->saved[1]==second;
}
