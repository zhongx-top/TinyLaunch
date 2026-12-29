#pragma once
// Two logical pixels, four colours. Frame 2 restores the previous canvas,
// frame 3 clears its rectangle and frame 4 has a transparent pixel.
inline bool TestGifWallpaper(const std::wstring& dir) {
    const BYTE fixture[]={
        'G','I','F','8','9','a',2,0,1,0,0x81,0,0,
        0,0,0, 255,0,0, 0,255,0, 0,0,255,
        33,249,4,4,1,0,0,0, 44,0,0,0,0,2,0,1,0,0, 2,2,12,83,0,
        33,249,4,12,8,0,0,0, 44,0,0,0,0,1,0,1,0,0, 2,2,84,1,0,
        33,249,4,8,4,0,0,0, 44,1,0,0,0,1,0,1,0,0, 2,2,92,1,0,
        33,249,4,5,4,0,0,0, 44,0,0,0,0,1,0,1,0,0, 2,2,68,1,0,59
    };
    auto path=JoinPath(dir,L"帧合成 测试.GIF");
    HANDLE out=CreateFileW(path.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
    if(out==INVALID_HANDLE_VALUE) return false;
    DWORD bytes=0;
    WriteFile(out,fixture,sizeof(fixture),&bytes,nullptr); CloseHandle(out);
    bool ok=bytes==sizeof(fixture);
    {
        gifwall::Decoder d;
        constexpr DWORD red=0xffff0000,green=0xff00ff00,blue=0xff0000ff;
        ok=ok && d.Open(path) && d.width==2 && d.height==1 && d.count==4 &&
            d.delay==34 && d.canvas[0]==red && d.canvas[1]==red &&
            d.Next() && d.delay==80 && d.canvas[0]==green && d.canvas[1]==red &&
            d.Next() && d.canvas[0]==red && d.canvas[1]==blue &&
            d.Next() && d.canvas[0]==red && d.canvas[1]==0 &&
            d.Next() && d.canvas[0]==red && d.canvas[1]==red;
        HWND parent=CreateWindowW(L"STATIC",L"",WS_POPUP,0,0,320,180,nullptr,nullptr,nullptr,nullptr);
        HWND iconLayer=CreateWindowW(L"STATIC",L"",WS_CHILD,0,0,320,180,parent,nullptr,nullptr,nullptr);
        HWND layer=ok && parent && iconLayer?gifwall::CreateLayer({parent,iconLayer},d):nullptr;
        ok=ok && layer && GetParent(layer)==parent && GetWindow(layer,GW_HWNDPREV)==iconLayer &&
            SendMessageW(layer,WM_NCHITTEST,0,0)==HTTRANSPARENT;
        if(layer) DestroyWindow(layer);
        RECT r1{0,0,180,180},r2{180,20,320,140};
        MapWindowPoints(parent,HWND_DESKTOP,(POINT*)&r1,2);
        MapWindowPoints(parent,HWND_DESKTOP,(POINT*)&r2,2);
        HWND left=gifwall::CreateLayer({parent,iconLayer},d,r1);
        HWND right=gifwall::CreateLayer({parent,iconLayer},d,r2);
        RECT actual1{},actual2{};
        ok=ok && left && right && GetWindowRect(left,&actual1) && GetWindowRect(right,&actual2) &&
            EqualRect(&actual1,&r1) && EqualRect(&actual2,&r2);
        if(left) DestroyWindow(left);
        ok=ok && IsWindow(right);
        if(right) DestroyWindow(right);
        if(parent) DestroyWindow(parent);
    }
    bool released=DeleteFileW(path.c_str())!=FALSE;
    return ok && released;
}
