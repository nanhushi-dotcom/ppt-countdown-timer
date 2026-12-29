// 演讲倒计时器 —— 纯 Win32 单文件版（无运行时依赖）
// 功能：悬浮置顶时钟/倒计时、幻灯片全屏放映自动计时、超时负号续走、
//       托盘图标（不占任务栏）、Electron 版同款界面风格
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#include <windows.h>
#include <commctrl.h>
#include <commdlg.h>
#include <shellapi.h>
#include <stdio.h>
#include <wchar.h>
#include <string.h>
#include <stdarg.h>
#include <objbase.h>

#define MAGIC RGB(1, 1, 1)
#define TIMER_TICK   1
#define TIMER_DETECT 2
#define WMAPP_TRAY   (WM_APP + 1)

#define CMD_SETTINGS 100
#define CMD_RESET    101
#define CMD_MODE     102
#define CMD_HIDE     103
#define CMD_EXIT     104

// 设置窗控件
#define IDC_P1     3001
#define IDC_P2     3002
#define IDC_P3     3003
#define IDC_P4     3004
#define IDC_P5     3005
#define IDC_MIN    3006
#define IDC_SEC    3007
#define IDC_APPLY  3008
#define IDC_AUTO   3009
#define IDC_SW1    3010
#define IDC_SW2    3011
#define IDC_SW3    3012
#define IDC_SW4    3013
#define IDC_TBAR   3014
#define IDC_PCT    3015
#define IDC_SOUND  3016
#define IDC_PAGENO 3017

static void ShowSettings(void);

// 按钮索引（自绘）
#define BTN_START 0
#define BTN_RESET 1
#define BTN_MODE  2
#define BTN_GEAR  3
#define BTN_COUNT 4

typedef struct {
    int durationSec, warnSec, dangerSec;
    COLORREF mainColor, warnColor, dangerColor, bgColor;
    int bgOpacity;      // 0..100
    int autoDetect, sound;
    int showSlide;      // 可选：显示幻灯片页码（当前/总数）
    int clockMode;      // 0=倒计时 1=时钟
    int x, y, w, h;
} Settings;

static Settings S;
static int g_total = 300, g_remain = 300, g_running = 0, g_ppt = 0;
static volatile LONG g_slideCur = 0, g_slideTotal = 0;
static volatile int g_stopSlide = 0;  // COM 查询线程写入
static HANDLE g_slideThread = NULL;
static HWND g_main = NULL, g_set = NULL;
static HBRUSH g_swatch[4] = {0};
static HFONT g_fontUI = NULL, g_fontSym = NULL;
static HWND g_tbar, g_pct, g_edMin, g_edSec, g_sw[4];
static HINSTANCE g_hinst;

// 悬浮窗按钮与悬停状态（自绘）
static RECT g_btnR[BTN_COUNT];
static int g_btnEnabled[BTN_COUNT] = {1, 1, 1, 1};
static int g_hover = 0, g_hoverBtn = -1, g_tracked = 0;
static int g_whiteInk = 0;   // 1 = 绘制 alpha 掩码时强制白色墨水

// 托盘
static NOTIFYICONDATAW g_nid;
static int g_trayAdded = 0;
static HICON g_hIcon = NULL;

static int imin(int a, int b) { return a < b ? a : b; }
static int imax(int a, int b) { return a > b ? a : b; }
static int clamp255(int v) { return v < 0 ? 0 : (v > 255 ? 255 : v); }
static POINT PtFromLp(LPARAM lp) {
    POINT p;
    p.x = (short)(lp & 0xFFFF);
    p.y = (short)((lp >> 16) & 0xFFFF);
    return p;
}

// ---------------- 设置存取（INI） ----------------
static void IniPath(wchar_t* buf, size_t n) {
    wchar_t appdata[MAX_PATH];
    GetEnvironmentVariableW(L"APPDATA", appdata, MAX_PATH);
    _snwprintf(buf, n, L"%s\\演讲倒计时器", appdata);
    CreateDirectoryW(buf, NULL);
    wcscat_s(buf, n, L"\\settings.ini");
}

static void SaveSettings(void) {
    wchar_t path[MAX_PATH], v[64];
    IniPath(path, MAX_PATH);
    _snwprintf(v, 64, L"%d", S.durationSec); WritePrivateProfileStringW(L"s", L"durationSec", v, path);
    _snwprintf(v, 64, L"%d", S.warnSec);     WritePrivateProfileStringW(L"s", L"warnSec", v, path);
    _snwprintf(v, 64, L"%d", S.dangerSec);   WritePrivateProfileStringW(L"s", L"dangerSec", v, path);
    _snwprintf(v, 64, L"#%02x%02x%02x", GetRValue(S.mainColor), GetGValue(S.mainColor), GetBValue(S.mainColor));
    WritePrivateProfileStringW(L"s", L"mainColor", v, path);
    _snwprintf(v, 64, L"#%02x%02x%02x", GetRValue(S.warnColor), GetGValue(S.warnColor), GetBValue(S.warnColor));
    WritePrivateProfileStringW(L"s", L"warnColor", v, path);
    _snwprintf(v, 64, L"#%02x%02x%02x", GetRValue(S.dangerColor), GetGValue(S.dangerColor), GetBValue(S.dangerColor));
    WritePrivateProfileStringW(L"s", L"dangerColor", v, path);
    _snwprintf(v, 64, L"#%02x%02x%02x", GetRValue(S.bgColor), GetGValue(S.bgColor), GetBValue(S.bgColor));
    WritePrivateProfileStringW(L"s", L"bgColor", v, path);
    _snwprintf(v, 64, L"%d", S.bgOpacity);   WritePrivateProfileStringW(L"s", L"bgOpacity", v, path);
    _snwprintf(v, 64, L"%d", S.autoDetect);  WritePrivateProfileStringW(L"s", L"autoDetect", v, path);
    _snwprintf(v, 64, L"%d", S.sound);       WritePrivateProfileStringW(L"s", L"sound", v, path);
    _snwprintf(v, 64, L"%d", S.showSlide);   WritePrivateProfileStringW(L"s", L"showSlide", v, path);
    _snwprintf(v, 64, L"%d", S.clockMode);   WritePrivateProfileStringW(L"s", L"clockMode", v, path);
    _snwprintf(v, 64, L"%d", S.x);           WritePrivateProfileStringW(L"win", L"x", v, path);
    _snwprintf(v, 64, L"%d", S.y);           WritePrivateProfileStringW(L"win", L"y", v, path);
    _snwprintf(v, 64, L"%d", S.w);           WritePrivateProfileStringW(L"win", L"w", v, path);
    _snwprintf(v, 64, L"%d", S.h);           WritePrivateProfileStringW(L"win", L"h", v, path);
}

static COLORREF ParseHex(const wchar_t* s, COLORREF def) {
    unsigned r, g, b;
    if (!s || swscanf(s, L"#%2x%2x%2x", &r, &g, &b) != 3) return def;
    return RGB(r, g, b);
}

static void LoadSettings(void) {
    wchar_t path[MAX_PATH], buf[64];
    IniPath(path, MAX_PATH);
    S.durationSec = GetPrivateProfileIntW(L"s", L"durationSec", 300, path);
    S.warnSec     = GetPrivateProfileIntW(L"s", L"warnSec", 60, path);
    S.dangerSec   = GetPrivateProfileIntW(L"s", L"dangerSec", 30, path);
    S.bgOpacity   = GetPrivateProfileIntW(L"s", L"bgOpacity", 35, path);
    S.autoDetect  = GetPrivateProfileIntW(L"s", L"autoDetect", 1, path);
    S.sound       = GetPrivateProfileIntW(L"s", L"sound", 1, path);
    S.showSlide   = GetPrivateProfileIntW(L"s", L"showSlide", 0, path);
    S.clockMode   = GetPrivateProfileIntW(L"s", L"clockMode", 0, path);
    GetPrivateProfileStringW(L"s", L"mainColor", L"#ffffff", buf, 64, path);
    S.mainColor = ParseHex(buf, RGB(255, 255, 255));
    GetPrivateProfileStringW(L"s", L"warnColor", L"#ffd24d", buf, 64, path);
    S.warnColor = ParseHex(buf, RGB(255, 210, 77));
    GetPrivateProfileStringW(L"s", L"dangerColor", L"#ff5252", buf, 64, path);
    S.dangerColor = ParseHex(buf, RGB(255, 82, 82));
    GetPrivateProfileStringW(L"s", L"bgColor", L"#000000", buf, 64, path);
    S.bgColor = ParseHex(buf, RGB(0, 0, 0));
    S.x = GetPrivateProfileIntW(L"win", L"x", -32001, path);
    S.y = GetPrivateProfileIntW(L"win", L"y", -32001, path);
    S.w = GetPrivateProfileIntW(L"win", L"w", 360, path);
    S.h = GetPrivateProfileIntW(L"win", L"h", 120, path);
    if (S.durationSec < 10 || S.durationSec > 14400) S.durationSec = 300;
    if (S.bgOpacity < 0 || S.bgOpacity > 100) S.bgOpacity = 35;
    if (S.w < 150) S.w = 360;
    if (S.h < 70) S.h = 120;
}

// ---------------- 颜色与文本 ----------------
static COLORREF Mix(COLORREF a, COLORREF b, double t) {
    return RGB((int)(GetRValue(a) + (GetRValue(b) - GetRValue(a)) * t),
               (int)(GetGValue(a) + (GetGValue(b) - GetGValue(a)) * t),
               (int)(GetBValue(a) + (GetBValue(b) - GetBValue(a)) * t));
}
static COLORREF DisplayBG(void) { return S.bgColor; }   // 透明度由逐像素 alpha 实现，不再往黑色压
static COLORREF ColorFor(void) {
    if (S.clockMode) return S.mainColor;
    if (g_remain <= S.dangerSec) return S.dangerColor;
    if (g_remain <= S.warnSec) return S.warnColor;
    return S.mainColor;
}
static void FmtTime(int s, wchar_t* out, size_t n) {
    const wchar_t* neg = s < 0 ? L"-" : L"";
    if (s < 0) s = -s;
    int m = s / 60, sec = s % 60;
    if (m >= 60) {
        int h = m / 60; m %= 60;
        _snwprintf(out, n, L"%s%d:%02d:%02d", neg, h, m, sec);
    } else {
        _snwprintf(out, n, L"%s%02d:%02d", neg, m, sec);
    }
}
static int DisplayText(wchar_t* out, size_t n) {
    if (S.clockMode) {
        SYSTEMTIME st;
        GetLocalTime(&st);
        _snwprintf(out, n, L"%02d:%02d:%02d", st.wHour, st.wMinute, st.wSecond);
    } else {
        FmtTime(g_remain, out, n);
    }
    return (int)wcslen(out);
}
static int FontPx(int w, int h, int chars) {
    double a = h * 0.60, b = (w * 0.86) / (chars * 0.58);
    double v = a < b ? a : b;
    return v < 12 ? 12 : (int)v;
}

// ---------------- 放映检测 ----------------
static int PptFullscreen(void) {
    HWND fg = GetForegroundWindow();
    if (!fg) return 0;
    DWORD pid = 0;
    GetWindowThreadProcessId(fg, &pid);
    HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    wchar_t exe[MAX_PATH] = L"";
    if (h) {
        DWORD n = MAX_PATH;
        QueryFullProcessImageNameW(h, 0, exe, &n);
        CloseHandle(h);
    }
    const wchar_t* name = exe;
    for (const wchar_t* p = exe; *p; p++) if (*p == L'\\') name = p + 1;
    if (_wcsicmp(name, L"powerpnt.exe") && _wcsicmp(name, L"wpp.exe") && _wcsicmp(name, L"wps.exe"))
        return 0;
    RECT r;
    GetWindowRect(fg, &r);
    HMONITOR mon = MonitorFromWindow(fg, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi;
    mi.cbSize = sizeof(mi);
    GetMonitorInfoW(mon, &mi);
    int full = r.left <= mi.rcMonitor.left && r.top <= mi.rcMonitor.top &&
               r.right >= mi.rcMonitor.right && r.bottom >= mi.rcMonitor.bottom;
    wchar_t cls[256];
    GetClassNameW(fg, cls, 256);
    _wcslwr(cls);
    int slide = wcsstr(cls, L"scrclass") != NULL;
    return full || slide;
}

// ---------------- 幻灯片页码（COM 自动化读取，后台线程） ----------------
static HRESULT DispProp(IDispatch* p, const wchar_t* name, VARIANT* out) {
    LPOLESTR names[1];
    names[0] = (LPOLESTR)name;
    DISPID id;
    HRESULT hr = p->lpVtbl->GetIDsOfNames(p, &IID_NULL, names, 1, LOCALE_USER_DEFAULT, &id);
    if (FAILED(hr)) return hr;
    DISPPARAMS dp;
    ZeroMemory(&dp, sizeof(dp));
    return p->lpVtbl->Invoke(p, id, &IID_NULL, LOCALE_USER_DEFAULT, DISPATCH_PROPERTYGET,
                             &dp, out, NULL, NULL);
}
static int VariantInt(VARIANT* v) {
    if (v->vt == VT_I4) return v->lVal;
    if (v->vt == VT_INT) return v->intVal;
    if (v->vt == VT_R8) return (int)v->dblVal;
    if (v->vt == VT_I2) return v->iVal;
    if (v->vt == VT_UI4) return (int)v->ulVal;
    return 0;
}
// 诊断日志：记录页码读取每一步，写到设置同目录 slide_debug.log
static void SlideLog(const wchar_t* fmt, ...) {
    wchar_t path[MAX_PATH], dir[MAX_PATH], line[512];
    GetEnvironmentVariableW(L"APPDATA", dir, MAX_PATH);
    _snwprintf(path, MAX_PATH, L"%s\\演讲倒计时器", dir);
    CreateDirectoryW(path, NULL);
    wcscat_s(path, MAX_PATH, L"\\slide_debug.log");
    FILE* f = _wfopen(path, L"a, ccs=UTF-8");
    if (!f) return;
    va_list ap; va_start(ap, fmt);
    vswprintf(line, 512, fmt, ap);
    va_end(ap);
    SYSTEMTIME st; GetLocalTime(&st);
    fwprintf(f, L"[%02d:%02d:%02d] %s\n", st.wHour, st.wMinute, st.wSecond, line);
    fclose(f);
}
// 从 ROT 枚举中找到 PowerPoint / WPS 演示的 Application 对象（GetActiveObject 失败时的兜底）
static IDispatch* FindAppViaRot(void) {
    IDispatch* app = NULL;
    IRunningObjectTable* rot = NULL;
    IEnumMoniker* em = NULL;
    if (FAILED(GetRunningObjectTable(0, &rot))) return NULL;
    if (FAILED(rot->lpVtbl->EnumRunning(rot, &em))) { rot->lpVtbl->Release(rot); return NULL; }
    IMoniker* mk = NULL;
    while (em->lpVtbl->Next(em, 1, &mk, NULL) == S_OK) {
        wchar_t* name = NULL;
        if (SUCCEEDED(mk->lpVtbl->GetDisplayName(mk, NULL, NULL, &name)) && name) {
            // PowerPoint 的 ROT moniker 通常是演示文稿文件路径，也可能含应用字样；
            // 逐个 GetObject 尝试，只要能 QI 出 IDispatch 且带 ActivePresentation 就认
            SlideLog(L"ROT条目: %s", name);
            {
                IUnknown* unk = NULL;
                if (SUCCEEDED(rot->lpVtbl->GetObject(rot, mk, &unk)) && unk) {
                    IDispatch* d = NULL;
                    HRESULT hr = unk->lpVtbl->QueryInterface(unk, &IID_IDispatch, (void**)&d);
                    if (SUCCEEDED(hr) && d) {
                        // 验证这个对象是不是演示应用：能否读到 ActivePresentation
                        VARIANT vt; VariantInit(&vt);
                        if (SUCCEEDED(DispProp(d, L"ActivePresentation", &vt))) {
                            app = d;   // 是 PowerPoint/WPS Application
                            SlideLog(L"ROT命中演示应用: %s", name);
                            VariantClear(&vt);
                        } else {
                            d->lpVtbl->Release(d);
                            VariantClear(&vt);
                        }
                    }
                    unk->lpVtbl->Release(unk);
                }
            }
            CoTaskMemFree(name);
        }
        mk->lpVtbl->Release(mk);
        if (app) break;
    }
    em->lpVtbl->Release(em);
    rot->lpVtbl->Release(rot);
    return app;
}
static void QuerySlideInfo(void) {
    IDispatch* app = NULL;
    const wchar_t* progs[] = { L"PowerPoint.Application", L"kwpp.Application", L"kwpp.Application.1", L"wpp.Application" };
    for (int i = 0; i < 4 && !app; i++) {
        CLSID clsid;
        IUnknown* unk = NULL;
        if (FAILED(CLSIDFromProgID(progs[i], &clsid))) {
            SlideLog(L"ProgID %s: CLSIDFromProgID 失败", progs[i]);
            continue;
        }
        HRESULT hr = GetActiveObject(&clsid, NULL, &unk);
        SlideLog(L"ProgID %s: GetActiveObject %s", progs[i], SUCCEEDED(hr) ? L"OK" : L"失败");
        if (FAILED(hr)) continue;
        hr = unk->lpVtbl->QueryInterface(unk, &IID_IDispatch, (void**)&app);
        unk->lpVtbl->Release(unk);
        if (FAILED(hr)) app = NULL;
    }
    if (!app) {
        SlideLog(L"GetActiveObject 全失败，尝试 ROT 枚举");
        app = FindAppViaRot();
    }
    if (!app) {
        // 限频，避免刷屏
        static DWORD lastLog = 0;
        DWORD now = GetTickCount();
        if (now - lastLog > 5000) { SlideLog(L"未找到演示应用对象，页码=0"); lastLog = now; }
        InterlockedExchange(&g_slideCur, 0);
        InterlockedExchange(&g_slideTotal, 0);
        return;
    }
    SlideLog(L"拿到 Application 对象，开始读属性");
    int cur = 0, total = 0;
    VARIANT vp, vs, vc, vw, vv, vsl, vi;
    VariantInit(&vp);
    HRESULT hrp = DispProp(app, L"ActivePresentation", &vp);
    SlideLog(L"ActivePresentation: %s (vt=%d)", SUCCEEDED(hrp) ? L"OK" : L"失败", (int)vp.vt);
    if (SUCCEEDED(hrp) && vp.vt == VT_DISPATCH && vp.pdispVal) {
        IDispatch* pres = vp.pdispVal;
        VariantInit(&vs);
        if (SUCCEEDED(DispProp(pres, L"Slides", &vs)) && vs.vt == VT_DISPATCH && vs.pdispVal) {
            VariantInit(&vc);
            HRESULT hc = DispProp(vs.pdispVal, L"Count", &vc);
            total = SUCCEEDED(hc) ? VariantInt(&vc) : 0;
            SlideLog(L"Slides.Count: %s -> %d (vt=%d)", SUCCEEDED(hc) ? L"OK" : L"失败", total, (int)vc.vt);
            VariantClear(&vc);
        } else SlideLog(L"Slides 属性失败");
        VariantClear(&vs);
        // 当前页：优先 SlideShowWindow.View.CurrentSlide.SlideIndex
        VariantInit(&vw);
        if (SUCCEEDED(DispProp(pres, L"SlideShowWindow", &vw)) && vw.vt == VT_DISPATCH && vw.pdispVal) {
            VariantInit(&vv);
            if (SUCCEEDED(DispProp(vw.pdispVal, L"View", &vv)) && vv.vt == VT_DISPATCH && vv.pdispVal) {
                VariantInit(&vsl);
                if (SUCCEEDED(DispProp(vv.pdispVal, L"CurrentSlide", &vsl)) && vsl.vt == VT_DISPATCH && vsl.pdispVal) {
                    VariantInit(&vi);
                    if (SUCCEEDED(DispProp(vsl.pdispVal, L"SlideIndex", &vi))) cur = VariantInt(&vi);
                    VariantClear(&vi);
                }
                VariantClear(&vsl);
                // WPS 部分版本用 View.Slide
                if (cur == 0) {
                    VariantInit(&vsl);
                    if (SUCCEEDED(DispProp(vv.pdispVal, L"Slide", &vsl)) && vsl.vt == VT_DISPATCH && vsl.pdispVal) {
                        VariantInit(&vi);
                        if (SUCCEEDED(DispProp(vsl.pdispVal, L"SlideIndex", &vi))) cur = VariantInt(&vi);
                        VariantClear(&vi);
                    }
                    VariantClear(&vsl);
                }
            }
            VariantClear(&vv);
        } else SlideLog(L"SlideShowWindow 属性失败（可能未在放映）");
        VariantClear(&vw);
        // 兜底：Application.ActiveWindow.View.Slide.SlideIndex（编辑状态也能取当前页）
        if (cur == 0) {
            VariantInit(&vw);
            if (SUCCEEDED(DispProp(app, L"ActiveWindow", &vw)) && vw.vt == VT_DISPATCH && vw.pdispVal) {
                VariantInit(&vv);
                if (SUCCEEDED(DispProp(vw.pdispVal, L"View", &vv)) && vv.vt == VT_DISPATCH && vv.pdispVal) {
                    VariantInit(&vsl);
                    if (SUCCEEDED(DispProp(vv.pdispVal, L"Slide", &vsl)) && vsl.vt == VT_DISPATCH && vsl.pdispVal) {
                        VariantInit(&vi);
                        if (SUCCEEDED(DispProp(vsl.pdispVal, L"SlideIndex", &vi))) cur = VariantInt(&vi);
                        VariantClear(&vi);
                    }
                    VariantClear(&vsl);
                }
                VariantClear(&vv);
            }
            VariantClear(&vw);
        }
    }
    VariantClear(&vp);
    app->lpVtbl->Release(app);
    SlideLog(L"读取结果: cur=%d total=%d", cur, total);
    InterlockedExchange(&g_slideCur, cur);
    InterlockedExchange(&g_slideTotal, total);
}
static DWORD WINAPI SlideThread(LPVOID p) {
    (void)p;
    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    int missStreak = 0;
    while (!g_stopSlide) {
        // 勾选后即持续查询（不再要求已进入放映），这样翻页/放映都能跟上
        if (S.showSlide) QuerySlideInfo();
        else {
            InterlockedExchange(&g_slideCur, 0);
            InterlockedExchange(&g_slideTotal, 0);
        }
        Sleep(900);
    }
    CoUninitialize();
    return 0;
}

static DWORD WINAPI BeepProc(LPVOID p) {
    (void)p;
    for (int i = 0; i < 3; i++) {
        Beep(880, 250);
        if (i < 2) Sleep(120);
    }
    return 0;
}
static void DoBeep(void) {
    if (!S.sound) return;
    CreateThread(NULL, 0, BeepProc, NULL, 0, NULL);
}

// ---------------- 主窗动作 ----------------
static void ApplyMode(void) {
    g_btnEnabled[BTN_START] = !S.clockMode;
    g_btnEnabled[BTN_RESET] = !S.clockMode;
    InvalidateRect(g_main, NULL, FALSE);
}
static void ToggleMode(void) {
    S.clockMode = !S.clockMode;
    SaveSettings();
    ApplyMode();
}
static void ResetTimer(void) {
    g_running = 0;
    g_remain = g_total;
    InvalidateRect(g_main, NULL, FALSE);
}
static void ToggleRun(void) {
    g_running = !g_running;
    if (g_running && g_remain <= 0 && !S.clockMode) g_remain = g_total;
    InvalidateRect(g_main, NULL, FALSE);
}
static void ApplyDuration(int sec) {
    if (sec < 10 || sec > 14400) return;
    S.durationSec = sec;
    g_total = sec;
    if (!g_running) g_remain = sec;
    SaveSettings();
    InvalidateRect(g_main, NULL, FALSE);
}
static void RefreshSwatches(void) {
    COLORREF cols[4] = { S.mainColor, S.warnColor, S.dangerColor, S.bgColor };
    for (int i = 0; i < 4; i++) {
        if (g_swatch[i]) DeleteObject(g_swatch[i]);
        g_swatch[i] = CreateSolidBrush(cols[i]);
    }
}

// ---------------- 托盘 ----------------
static HICON MakeClockIcon(void) {
    const int sz = 32;
    HDC screen = GetDC(NULL);
    HDC mem = CreateCompatibleDC(screen);
    HDC msk = CreateCompatibleDC(screen);
    HBITMAP bmp = CreateCompatibleBitmap(screen, sz, sz);
    HBITMAP mask = CreateBitmap(sz, sz, 1, 1, NULL);
    HBITMAP ob = (HBITMAP)SelectObject(mem, bmp);
    HBITMAP om = (HBITMAP)SelectObject(msk, mask);
    // 掩码：圆内不透明、圆外透明
    HBRUSH wbr = CreateSolidBrush(RGB(255, 255, 255));
    RECT r0 = { 0, 0, sz, sz };
    FillRect(msk, &r0, wbr);
    HBRUSH bbr = CreateSolidBrush(RGB(0, 0, 0));
    HBRUSH obr = (HBRUSH)SelectObject(msk, bbr);
    Ellipse(msk, 2, 2, sz - 2, sz - 2);
    SelectObject(msk, obr);
    DeleteObject(bbr);
    DeleteObject(wbr);
    // 表盘
    HBRUSH face = CreateSolidBrush(RGB(30, 34, 44));
    HPEN pen = CreatePen(PS_SOLID, 2, RGB(80, 180, 255));
    HBRUSH of2 = (HBRUSH)SelectObject(mem, face);
    HPEN op = (HPEN)SelectObject(mem, pen);
    Ellipse(mem, 2, 2, sz - 2, sz - 2);
    // 指针
    HPEN hw = CreatePen(PS_SOLID, 2, RGB(255, 255, 255));
    HPEN ohw = (HPEN)SelectObject(mem, hw);
    SelectObject(mem, ohw);
    MoveToEx(mem, 16, 16, NULL);
    LineTo(mem, 9, 11);
    HPEN hr = CreatePen(PS_SOLID, 2, RGB(255, 90, 90));
    HPEN ohr = (HPEN)SelectObject(mem, hr);
    SelectObject(mem, ohr);
    MoveToEx(mem, 16, 16, NULL);
    LineTo(mem, 21, 7);
    HBRUSH dot = CreateSolidBrush(RGB(255, 220, 80));
    HBRUSH od = (HBRUSH)SelectObject(mem, dot);
    Ellipse(mem, 14, 14, 18, 18);
    SelectObject(mem, od);
    ICONINFO ii;
    ZeroMemory(&ii, sizeof(ii));
    ii.fIcon = TRUE;
    ii.hbmMask = mask;
    ii.hbmColor = bmp;
    HICON icon = CreateIconIndirect(&ii);
    // 清理
    SelectObject(mem, of2);
    SelectObject(mem, op);
    SelectObject(mem, ob);
    SelectObject(msk, om);
    DeleteObject(bmp);
    DeleteObject(mask);
    DeleteObject(face);
    DeleteObject(pen);
    DeleteObject(hw);
    DeleteObject(hr);
    DeleteObject(dot);
    DeleteDC(mem);
    DeleteDC(msk);
    ReleaseDC(NULL, screen);
    return icon;
}

static void TrayAdd(HWND hwnd) {
    if (g_trayAdded) return;
    ZeroMemory(&g_nid, sizeof(g_nid));
    g_nid.cbSize = sizeof(g_nid);
    g_nid.hWnd = hwnd;
    g_nid.uID = 1;
    g_nid.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
    g_nid.uCallbackMessage = WMAPP_TRAY;
    g_nid.hIcon = g_hIcon;
    lstrcpynW(g_nid.szTip, L"演讲倒计时器", 64);
    Shell_NotifyIconW(NIM_ADD, &g_nid);
    g_trayAdded = 1;
}
static void TrayDel(HWND hwnd) {
    if (!g_trayAdded) return;
    (void)hwnd;
    Shell_NotifyIconW(NIM_DELETE, &g_nid);
    g_trayAdded = 0;
}

// ---------------- 菜单 ----------------
static void DoContextMenu(POINT pt, int allowHide) {
    HMENU m = CreatePopupMenu();
    AppendMenuW(m, MF_STRING, CMD_SETTINGS, L"设置…");
    AppendMenuW(m, MF_STRING, CMD_RESET, L"复位倒计时");
    AppendMenuW(m, MF_STRING, CMD_MODE, S.clockMode ? L"切换为倒计时" : L"切换为时钟");
    if (allowHide) AppendMenuW(m, MF_STRING, CMD_HIDE, L"隐藏悬浮窗（托盘可召回）");
    AppendMenuW(m, MF_SEPARATOR, 0, NULL);
    AppendMenuW(m, MF_STRING, CMD_EXIT, L"退出");
    SetForegroundWindow(g_main);
    int cmd = TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTBUTTON, pt.x, pt.y, 0, g_main, NULL);
    PostMessageW(g_main, WM_NULL, 0, 0);
    DestroyMenu(m);
    if (cmd == CMD_SETTINGS) {
        if (!IsWindowVisible(g_main)) ShowWindow(g_main, SW_SHOW);
        ShowSettings();
    }
    else if (cmd == CMD_RESET) ResetTimer();
    else if (cmd == CMD_MODE) ToggleMode();
    else if (cmd == CMD_HIDE) ShowWindow(g_main, SW_HIDE);
    else if (cmd == CMD_EXIT) DestroyWindow(g_main);
}

// ---------------- 按钮布局与绘制 ----------------
static void LayoutBtns(int w) {
    // 从右往左：⚙ ⇄ ↺ ▶（缩小版，右上角一排）
    SetRect(&g_btnR[BTN_GEAR],  w - 26, 3, w - 6,  21);
    SetRect(&g_btnR[BTN_MODE],  w - 48, 3, w - 28, 21);
    SetRect(&g_btnR[BTN_RESET], w - 70, 3, w - 50, 21);
    SetRect(&g_btnR[BTN_START], w - 92, 3, w - 72, 21);
}
static int HitBtn(POINT pt) {
    for (int i = 0; i < BTN_COUNT; i++)
        if (g_btnEnabled[i] && PtInRect(&g_btnR[i], pt)) return i;
    return -1;
}
static void DrawBtns(HDC mem) {
    // 鼠标不在悬浮窗上时完全不显示按钮
    if (!g_hover) return;
    COLORREF bgc = DisplayBG();
    static const wchar_t* glyphs[BTN_COUNT] = { L"▶", L"↺", L"🕐", L"⚙" };
    HFONT bf = 0, obf = 0;
    for (int i = 0; i < BTN_COUNT; i++) {
        if (!g_btnEnabled[i]) continue;
        const wchar_t* g = glyphs[i];
        if (i == BTN_START && g_running) g = L"⏸";
        if (!bf) {
            int h = g_btnR[i].bottom - g_btnR[i].top - 4;
            bf = CreateFontW(-h, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET,
                OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY,
                DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI Symbol");
            obf = (HFONT)SelectObject(mem, bf);
        }
        COLORREF c;
        if (g_whiteInk) c = RGB(255, 255, 255);
        else if (g_hoverBtn == i) c = RGB(255, 255, 255);
        else c = Mix(bgc, RGB(255, 255, 255), 0.45);
        SetTextColor(mem, c);
        RECT r = g_btnR[i];
        DrawTextW(mem, g, -1, &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    }
    if (bf) {
        SelectObject(mem, obf);
        DeleteObject(bf);
    }
}

// ---------------- 设置窗 ----------------
static void SyncSettingsUI(void) {
    if (!g_set) return;
    wchar_t v[16];
    _snwprintf(v, 16, L"%d", S.durationSec / 60);
    SetWindowTextW(g_edMin, v);
    _snwprintf(v, 16, L"%d", S.durationSec % 60);
    SetWindowTextW(g_edSec, v);
    SendMessage(g_tbar, TBM_SETPOS, TRUE, S.bgOpacity);
    _snwprintf(v, 16, L"%d%%", S.bgOpacity);
    SetWindowTextW(g_pct, v);
    SendMessage(GetDlgItem(g_set, IDC_AUTO), BM_SETCHECK, S.autoDetect ? BST_CHECKED : BST_UNCHECKED, 0);
    SendMessage(GetDlgItem(g_set, IDC_SOUND), BM_SETCHECK, S.sound ? BST_CHECKED : BST_UNCHECKED, 0);
    SendMessage(GetDlgItem(g_set, IDC_PAGENO), BM_SETCHECK, S.showSlide ? BST_CHECKED : BST_UNCHECKED, 0);
    RefreshSwatches();
}

static int PickColor(HWND parent, COLORREF* p) {
    static COLORREF cust[16];
    CHOOSECOLORW cc;
    ZeroMemory(&cc, sizeof(cc));
    cc.lStructSize = sizeof(cc);
    cc.hwndOwner = parent;
    cc.lpCustColors = cust;
    cc.rgbResult = *p;
    cc.Flags = CC_FULLOPEN | CC_RGBINIT;
    if (!ChooseColorW(&cc)) return 0;
    *p = cc.rgbResult;
    return 1;
}

static LRESULT CALLBACK SetProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_CREATE: {
        g_hinst = ((LPCREATESTRUCTW)lp)->hInstance;
        HFONT f = g_fontUI;
        CreateWindowExW(0, L"BUTTON", L"倒计时时长", WS_CHILD | WS_VISIBLE | BS_GROUPBOX,
            12, 8, 376, 106, hwnd, NULL, g_hinst, NULL);
        struct { int id; const wchar_t* t; } presets[5] = {
            {IDC_P1, L"3 分钟"}, {IDC_P2, L"5 分钟"}, {IDC_P3, L"8 分钟"},
            {IDC_P4, L"10 分钟"}, {IDC_P5, L"15 分钟"} };
        for (int i = 0; i < 5; i++) {
            HWND b = CreateWindowExW(0, L"BUTTON", presets[i].t, WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                24 + i * 70, 30, 64, 26, hwnd, (HMENU)(INT_PTR)presets[i].id, g_hinst, NULL);
            SendMessage(b, WM_SETFONT, (WPARAM)f, TRUE);
        }
        CreateWindowExW(0, L"STATIC", L"自定义", WS_CHILD | WS_VISIBLE,
            24, 72, 48, 20, hwnd, NULL, g_hinst, NULL);
        g_edMin = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"5", WS_CHILD | WS_VISIBLE | ES_NUMBER,
            76, 70, 44, 22, hwnd, (HMENU)(INT_PTR)IDC_MIN, g_hinst, NULL);
        CreateWindowExW(0, L"STATIC", L"分", WS_CHILD | WS_VISIBLE,
            124, 72, 18, 20, hwnd, NULL, g_hinst, NULL);
        g_edSec = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"0", WS_CHILD | WS_VISIBLE | ES_NUMBER,
            146, 70, 44, 22, hwnd, (HMENU)(INT_PTR)IDC_SEC, g_hinst, NULL);
        CreateWindowExW(0, L"STATIC", L"秒", WS_CHILD | WS_VISIBLE,
            194, 72, 18, 20, hwnd, NULL, g_hinst, NULL);
        HWND bApply = CreateWindowExW(0, L"BUTTON", L"应用", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
            222, 68, 56, 26, hwnd, (HMENU)(INT_PTR)IDC_APPLY, g_hinst, NULL);
        SendMessage(bApply, WM_SETFONT, (WPARAM)f, TRUE);
        CreateWindowExW(0, L"BUTTON", L"放映联动", WS_CHILD | WS_VISIBLE | BS_GROUPBOX,
            12, 120, 376, 64, hwnd, NULL, g_hinst, NULL);
        HWND ck1 = CreateWindowExW(0, L"BUTTON", L"幻灯片全屏放映时自动开始，退出放映自动暂停",
            WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX, 24, 142, 356, 22, hwnd,
            (HMENU)(INT_PTR)IDC_AUTO, g_hinst, NULL);
        SendMessage(ck1, WM_SETFONT, (WPARAM)f, TRUE);
        CreateWindowExW(0, L"BUTTON", L"颜色（点击色块修改）", WS_CHILD | WS_VISIBLE | BS_GROUPBOX,
            12, 190, 376, 200, hwnd, NULL, g_hinst, NULL);
        struct { int id; const wchar_t* t; } rows[4] = {
            {IDC_SW1, L"正常文字"}, {IDC_SW2, L"最后 1 分钟"},
            {IDC_SW3, L"最后 30 秒/超时"}, {IDC_SW4, L"背景色"} };
        for (int i = 0; i < 4; i++) {
            CreateWindowExW(0, L"STATIC", rows[i].t, WS_CHILD | WS_VISIBLE,
                24, 218 + i * 32, 110, 20, hwnd, NULL, g_hinst, NULL);
            g_sw[i] = CreateWindowExW(0, L"STATIC", L"", WS_CHILD | WS_VISIBLE | SS_NOTIFY | WS_BORDER,
                140, 214 + i * 32, 64, 24, hwnd, (HMENU)(INT_PTR)rows[i].id, g_hinst, NULL);
        }
        CreateWindowExW(0, L"STATIC", L"背景透明度", WS_CHILD | WS_VISIBLE,
            24, 350, 70, 20, hwnd, NULL, g_hinst, NULL);
        g_tbar = CreateWindowExW(0, TRACKBAR_CLASS, L"", WS_CHILD | WS_VISIBLE | TBS_HORZ | TBS_AUTOTICKS,
            100, 340, 190, 34, hwnd, (HMENU)(INT_PTR)IDC_TBAR, g_hinst, NULL);
        SendMessage(g_tbar, TBM_SETRANGE, TRUE, MAKELPARAM(0, 100));
        SendMessage(g_tbar, TBM_SETPAGESIZE, 0, 5);
        g_pct = CreateWindowExW(0, L"STATIC", L"35%", WS_CHILD | WS_VISIBLE,
            300, 350, 48, 20, hwnd, NULL, g_hinst, NULL);
        CreateWindowExW(0, L"BUTTON", L"提醒", WS_CHILD | WS_VISIBLE | BS_GROUPBOX,
            12, 396, 376, 72, hwnd, NULL, g_hinst, NULL);
        HWND ck2 = CreateWindowExW(0, L"BUTTON", L"时间到时响铃提示（三声）",
            WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX, 24, 414, 300, 22, hwnd,
            (HMENU)(INT_PTR)IDC_SOUND, g_hinst, NULL);
        SendMessage(ck2, WM_SETFONT, (WPARAM)f, TRUE);
        HWND ck3 = CreateWindowExW(0, L"BUTTON", L"显示幻灯片页码（当前/总数，放映时）",
            WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX, 24, 438, 340, 22, hwnd,
            (HMENU)(INT_PTR)IDC_PAGENO, g_hinst, NULL);
        SendMessage(ck3, WM_SETFONT, (WPARAM)f, TRUE);
        HWND kids[64]; int n = 0;
        HWND it = GetWindow(hwnd, GW_CHILD);
        while (it && n < 64) { kids[n++] = it; it = GetWindow(it, GW_HWNDNEXT); }
        for (int i = 0; i < n; i++) SendMessage(kids[i], WM_SETFONT, (WPARAM)f, TRUE);
        SyncSettingsUI();
        return 0;
    }
    case WM_CTLCOLORSTATIC: {
        HWND c = (HWND)lp;
        int id = GetDlgCtrlID(c);
        if (id >= IDC_SW1 && id <= IDC_SW4) return (LRESULT)g_swatch[id - IDC_SW1];
        SetBkMode((HDC)wp, TRANSPARENT);
        return (LRESULT)GetSysColorBrush(COLOR_BTNFACE);
    }
    case WM_HSCROLL:
        if ((HWND)lp == g_tbar) {
            S.bgOpacity = (int)SendMessage(g_tbar, TBM_GETPOS, 0, 0);
            wchar_t v[16];
            _snwprintf(v, 16, L"%d%%", S.bgOpacity);
            SetWindowTextW(g_pct, v);
            SaveSettings();
            InvalidateRect(g_main, NULL, FALSE);
        }
        return 0;
    case WM_COMMAND: {
        int id = LOWORD(wp);
        if (id >= IDC_P1 && id <= IDC_P5) {
            int mins[5] = { 3, 5, 8, 10, 15 };
            ApplyDuration(mins[id - IDC_P1] * 60);
            SyncSettingsUI();
        } else if (id == IDC_APPLY) {
            wchar_t a[16], b[16];
            GetWindowTextW(g_edMin, a, 16);
            GetWindowTextW(g_edSec, b, 16);
            ApplyDuration(_wtoi(a) * 60 + _wtoi(b));
        } else if (id == IDC_AUTO) {
            S.autoDetect = SendMessage(GetDlgItem(hwnd, IDC_AUTO), BM_GETCHECK, 0, 0) == BST_CHECKED;
            SaveSettings();
        } else if (id == IDC_SOUND) {
            S.sound = SendMessage(GetDlgItem(hwnd, IDC_SOUND), BM_GETCHECK, 0, 0) == BST_CHECKED;
            SaveSettings();
        } else if (id == IDC_PAGENO) {
            S.showSlide = SendMessage(GetDlgItem(hwnd, IDC_PAGENO), BM_GETCHECK, 0, 0) == BST_CHECKED;
            SaveSettings();
            InvalidateRect(g_main, NULL, FALSE);
        } else if (id >= IDC_SW1 && id <= IDC_SW4) {
            COLORREF* target[4] = { &S.mainColor, &S.warnColor, &S.dangerColor, &S.bgColor };
            COLORREF c = *target[id - IDC_SW1];
            if (PickColor(hwnd, &c)) {
                *target[id - IDC_SW1] = c;
                SaveSettings();
                RefreshSwatches();
                InvalidateRect(g_sw[id - IDC_SW1], NULL, TRUE);
                InvalidateRect(g_main, NULL, FALSE);
            }
        }
        return 0;
    }
    case WM_CLOSE:
        ShowWindow(hwnd, SW_HIDE);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

static void ShowSettings(void) {
    if (!g_set) {
        g_set = CreateWindowExW(0, L"TimerSetCls", L"倒计时器设置",
            WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX,
            CW_USEDEFAULT, CW_USEDEFAULT, 410, 548, NULL, NULL, g_hinst, NULL);
    }
    SyncSettingsUI();
    ShowWindow(g_set, SW_SHOW);
    SetForegroundWindow(g_set);
}

// ---------------- 主窗过程 ----------------
static LRESULT CALLBACK MainProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_CREATE:
        // 逐像素 alpha（UpdateLayeredWindow），不再用 colorkey
        SetTimer(hwnd, TIMER_TICK, 1000, NULL);
        SetTimer(hwnd, TIMER_DETECT, 300, NULL);
        ApplyMode();
        TrayAdd(hwnd);
        return 0;
    case WM_SHOWWINDOW:
        // 每次显示（含托盘隐藏后再显示）都重新绘制一次内容
        if (wp) InvalidateRect(hwnd, NULL, FALSE);
        return 0;
    case WM_NCCALCSIZE:
        // WS_THICKFRAME 的非客户区边框清零：去掉顶部白线，客户区占满窗口；
        // 保留 WS_THICKFRAME 以维持边缘拖拽缩放
        if (wp) return 0;
        break;
    case WM_NCHITTEST: {
        // 非客户区被清零后，边缘缩放热点需手动返回
        POINTS p = MAKEPOINTS(lp);
        POINT pt = { p.x, p.y };
        RECT wr;
        GetWindowRect(hwnd, &wr);
        int m = 8;
        int left = pt.x - wr.left < m, right = wr.right - pt.x < m;
        int top = pt.y - wr.top < m, bottom = wr.bottom - pt.y < m;
        if (!left && !right && !top && !bottom) return HTCLIENT;
        if (top && left) return HTTOPLEFT;
        if (top && right) return HTTOPRIGHT;
        if (bottom && left) return HTBOTTOMLEFT;
        if (bottom && right) return HTBOTTOMRIGHT;
        if (left) return HTLEFT;
        if (right) return HTRIGHT;
        if (top) return HTTOP;
        return HTBOTTOM;
    }
    case WM_SIZE:
        LayoutBtns(LOWORD(lp));
        InvalidateRect(hwnd, NULL, FALSE);
        return 0;
    case WM_GETMINMAXINFO: {
        MINMAXINFO* mmi = (MINMAXINFO*)lp;
        mmi->ptMinTrackSize.x = 150;
        mmi->ptMinTrackSize.y = 70;
        return 0;
    }
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        // 逐像素 alpha 合成：背景带真实透明度，文字/按钮保持不透明
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);
        // 用窗口实际尺寸绘制与提交：UpdateLayeredWindow 会按传入尺寸改窗口大小，
        // 若用客户区尺寸（与窗口尺寸存在 DPI 差异）会形成“每次重绘缩一圈”的反馈
        RECT wr;
        GetWindowRect(hwnd, &wr);
        int w = wr.right - wr.left, h = wr.bottom - wr.top;
        if (w <= 0 || h <= 0) { EndPaint(hwnd, &ps); return 0; }
        RECT rc = { 0, 0, w, h };

        BITMAPINFO bmi;
        memset(&bmi, 0, sizeof(bmi));
        bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bmi.bmiHeader.biWidth = w;
        bmi.bmiHeader.biHeight = -h;        // top-down
        bmi.bmiHeader.biPlanes = 1;
        bmi.bmiHeader.biBitCount = 32;
        bmi.bmiHeader.biCompression = BI_RGB;

        void* bitsCol = NULL;
        void* bitsMsk = NULL;
        HDC mem = CreateCompatibleDC(hdc);
        HDC msk = CreateCompatibleDC(hdc);
        HBITMAP bmpCol = CreateDIBSection(hdc, &bmi, DIB_RGB_COLORS, &bitsCol, NULL, 0);
        HBITMAP bmpMsk = CreateDIBSection(hdc, &bmi, DIB_RGB_COLORS, &bitsMsk, NULL, 0);
        HBITMAP obCol = (HBITMAP)SelectObject(mem, bmpCol);
        HBITMAP obMsk = (HBITMAP)SelectObject(msk, bmpMsk);

        // ---- 主图：不透明地画出最终外观（背景 + 文字 + 按钮） ----
        RECT full = {0, 0, w, h};
        COLORREF bgc = DisplayBG();
        HBRUSH bg = CreateSolidBrush(bgc);
        HBRUSH ob2 = (HBRUSH)SelectObject(mem, bg);
        SelectObject(mem, GetStockObject(NULL_PEN));
        Rectangle(mem, 0, 0, w, h);
        SelectObject(mem, ob2);
        DeleteObject(bg);

        wchar_t t[32];
        int n = DisplayText(t, 32);
        int px = FontPx(w, h, n);
        // 页码可选显示：启用且在放映中时，数字占上方，页码显示在下方一行
        int cur = g_slideCur, total = g_slideTotal;
        int showPg = S.showSlide && !S.clockMode && cur > 0 && total > 0;
        wchar_t pg[32] = L"";
        if (showPg) _snwprintf(pg, 32, L"%d/%d", cur, total);
        int split = showPg ? (int)(h * 0.66) : h;
        HFONT f = CreateFontW(-px, 0, 0, 0, FW_BOLD, 0, 0, 0, DEFAULT_CHARSET,
            OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY,
            DEFAULT_PITCH | FF_DONTCARE, L"Microsoft YaHei");
        HFONT of = (HFONT)SelectObject(mem, f);
        SetBkMode(mem, TRANSPARENT);
        SetTextColor(mem, ColorFor());
        RECT tr = { 0, 0, w, split };
        DrawTextW(mem, t, -1, &tr, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        SelectObject(mem, of);
        DeleteObject(f);
        if (showPg) {
            int ph = imax(11, imin(18, h - split - 4));
            HFONT pf = CreateFontW(-ph, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET,
                OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY,
                DEFAULT_PITCH | FF_DONTCARE, L"Microsoft YaHei");
            HFONT opf = (HFONT)SelectObject(mem, pf);
            SetTextColor(mem, ColorFor());
            RECT pr = { 0, split, w, h };
            DrawTextW(mem, pg, -1, &pr, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
            SelectObject(mem, opf);
            DeleteObject(pf);
        }
        DrawBtns(mem);

        // ---- 掩码图：黑底，白墨重画文字与按钮（antialias → 覆盖率） ----
        HBRUSH kb = CreateSolidBrush(RGB(0, 0, 0));
        FillRect(msk, &full, kb);
        DeleteObject(kb);
        g_whiteInk = 1;
        f = CreateFontW(-px, 0, 0, 0, FW_BOLD, 0, 0, 0, DEFAULT_CHARSET,
            OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY,
            DEFAULT_PITCH | FF_DONTCARE, L"Microsoft YaHei");
        of = (HFONT)SelectObject(msk, f);
        SetBkMode(msk, TRANSPARENT);
        SetTextColor(msk, RGB(255, 255, 255));
        tr = (RECT){ 0, 0, w, split };
        DrawTextW(msk, t, -1, &tr, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        if (showPg) {
            int ph = imax(11, imin(18, h - split - 4));
            HFONT pf = CreateFontW(-ph, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET,
                OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY,
                DEFAULT_PITCH | FF_DONTCARE, L"Microsoft YaHei");
            HFONT opf = (HFONT)SelectObject(msk, pf);
            RECT pr = { 0, split, w, h };
            DrawTextW(msk, pg, -1, &pr, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
            SelectObject(msk, opf);
            DeleteObject(pf);
        }
        SelectObject(msk, of);
        DeleteObject(f);
        DrawBtns(msk);
        g_whiteInk = 0;

        // ---- 逐像素合成 premultiplied ARGB（带圆角裁剪） ----
        int aBg = (int)(S.bgOpacity * 255 / 100);
        // 圆角半径：随窗口高度自适应，约 1/4 高，限制在 10~28px
        int radius = imax(10, imin(28, h / 4));
        int rr = radius * radius;
        // 四角圆心
        int cxs[2] = { radius, w - 1 - radius };
        int cys[2] = { radius, h - 1 - radius };
        DWORD* pc = (DWORD*)bitsCol;
        const DWORD* pm = (const DWORD*)bitsMsk;
        for (int y = 0; y < h; y++) {
            for (int x = 0; x < w; x++) {
                int i = y * w + x;
                int cov = (pm[i] & 0xFF);                 // 掩码 G 通道 = 文字覆盖率
                int a = aBg + (255 - aBg) * cov / 255;    // 文字像素趋近 255
                // 圆角：只裁四角方形区域内的像素，按到圆心的距离平滑过渡
                int inX = (x < radius) ? 0 : ((x > w - 1 - radius) ? 1 : -1);
                int inY = (y < radius) ? 0 : ((y > h - 1 - radius) ? 1 : -1);
                if (inX >= 0 && inY >= 0) {
                    int dx = x - cxs[inX], dy = y - cys[inY];
                    int d2 = dx * dx + dy * dy;
                    if (d2 >= rr) { pc[i] = 0; continue; }         // 圆外全透明
                    if (d2 > (radius - 1) * (radius - 1)) {        // 边缘 1px 抗锯齿
                        a = a * (rr - d2) / (rr - (radius - 1) * (radius - 1));
                    }
                }
                DWORD c = pc[i] & 0x00FFFFFF;             // BGR
                if (a == 0) { pc[i] = 0; continue; }
                int b = (int)(c & 0xFF) * a / 255;
                int g = (int)((c >> 8) & 0xFF) * a / 255;
                int r = (int)((c >> 16) & 0xFF) * a / 255;
                pc[i] = ((DWORD)a << 24) | ((DWORD)r << 16) | ((DWORD)g << 8) | (DWORD)b;
            }
        }

        // ---- 提交到窗口 ----
        POINT ptDst = { wr.left, wr.top };
        POINT ptSrc = { 0, 0 };
        SIZE  sz = { w, h };
        BLENDFUNCTION bf = { AC_SRC_OVER, 0, 255, AC_SRC_ALPHA };
        UpdateLayeredWindow(hwnd, hdc, &ptDst, &sz, mem, &ptSrc, 0, &bf, ULW_ALPHA);

        SelectObject(mem, obCol);
        SelectObject(msk, obMsk);
        DeleteObject(bmpCol);
        DeleteObject(bmpMsk);
        DeleteDC(mem);
        DeleteDC(msk);
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_TIMER:
        if (wp == TIMER_TICK) {
            if (!S.clockMode && g_running) {
                g_remain--;
                if (g_remain == 0) DoBeep();
                InvalidateRect(hwnd, NULL, FALSE);
            } else if (S.clockMode) {
                InvalidateRect(hwnd, NULL, FALSE);
            }
        } else if (wp == TIMER_DETECT) {
            // 页码由后台线程更新，发现变化就重绘
            static int lastCur = -1, lastTotal = -1;
            int c = g_slideCur, t = g_slideTotal;
            if (S.showSlide && (c != lastCur || t != lastTotal)) {
                lastCur = c; lastTotal = t;
                InvalidateRect(hwnd, NULL, FALSE);
            }
            int v = PptFullscreen();
            if (v != g_ppt) {
                g_ppt = v;
                if (S.autoDetect) {
                    if (v) {
                        // 每次进入全屏放映都从“设定的总时长”重新开始，
                        // 上一场残留/暂停的剩余时间一律作废
                        g_remain = g_total;
                        g_running = 1;
                    } else {
                        // 结束放映：立即停止，并把显示复位到设定的总时长
                        g_running = 0;
                        g_remain = g_total;
                    }
                }
                InvalidateRect(hwnd, NULL, FALSE);
            }
        }
        return 0;
    case WM_MOUSEMOVE: {
        if (!g_tracked) {
            TRACKMOUSEEVENT tme;
            tme.cbSize = sizeof(tme);
            tme.dwFlags = TME_LEAVE;
            tme.hwndTrack = hwnd;
            tme.dwHoverTime = 0;
            TrackMouseEvent(&tme);
            g_tracked = 1;
            g_hover = 1;
            InvalidateRect(hwnd, NULL, FALSE);
        }
        POINT pt = PtFromLp(lp);
        int h = HitBtn(pt);
        if (h != g_hoverBtn) {
            g_hoverBtn = h;
            InvalidateRect(hwnd, NULL, FALSE);
        }
        return 0;
    }
    case WM_MOUSELEAVE:
        g_tracked = 0;
        g_hover = 0;
        g_hoverBtn = -1;
        InvalidateRect(hwnd, NULL, FALSE);
        return 0;
    case WM_LBUTTONDOWN: {
        POINT pt = PtFromLp(lp);
        int b = HitBtn(pt);
        if (b == BTN_START) ToggleRun();
        else if (b == BTN_RESET) ResetTimer();
        else if (b == BTN_MODE) ToggleMode();
        else if (b == BTN_GEAR) ShowSettings();
        else PostMessageW(hwnd, WM_NCLBUTTONDOWN, HTCAPTION, 0);
        return 0;
    }
    case WM_LBUTTONDBLCLK: {
        POINT pt = PtFromLp(lp);
        if (!S.clockMode && HitBtn(pt) < 0) ResetTimer();
        return 0;
    }
    case WM_NCLBUTTONDBLCLK:
        if (!S.clockMode) ResetTimer();
        return 0;
    case WM_RBUTTONUP: {
        POINT pt;
        GetCursorPos(&pt);
        DoContextMenu(pt, 1);
        return 0;
    }
    case WMAPP_TRAY:
        if (lp == WM_LBUTTONUP) {
            if (IsWindowVisible(hwnd)) ShowWindow(hwnd, SW_HIDE);
            else {
                ShowWindow(hwnd, SW_SHOW);
                SetForegroundWindow(hwnd);
            }
        } else if (lp == WM_RBUTTONUP) {
            POINT pt;
            GetCursorPos(&pt);
            if (!IsWindowVisible(hwnd)) ShowWindow(hwnd, SW_SHOW);
            DoContextMenu(pt, 1);
        }
        return 0;
    case WM_DESTROY: {
        RECT r;
        GetWindowRect(hwnd, &r);
        S.x = r.left; S.y = r.top; S.w = r.right - r.left; S.h = r.bottom - r.top;
        SaveSettings();
        KillTimer(hwnd, TIMER_TICK);
        KillTimer(hwnd, TIMER_DETECT);
        g_stopSlide = 1;
        TrayDel(hwnd);
        PostQuitMessage(0);
        return 0;
    }
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE hPrev, PWSTR cmd, int show) {
    (void)hPrev; (void)cmd;
    g_hinst = hInst;
    SetProcessDPIAware();
    InitCommonControls();
    LoadSettings();
    g_total = S.durationSec;
    g_remain = g_total;
    g_slideThread = CreateThread(NULL, 0, SlideThread, NULL, 0, NULL);  // 后台读取幻灯片页码
    RefreshSwatches();
    g_hIcon = MakeClockIcon();

    g_fontUI = CreateFontW(-13, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET,
        OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
        DEFAULT_PITCH | FF_DONTCARE, L"Microsoft YaHei");
    g_fontSym = CreateFontW(-14, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET,
        OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
        DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI Symbol");

    WNDCLASSW wc;
    ZeroMemory(&wc, sizeof(wc));
    wc.lpfnWndProc = MainProc;
    wc.hInstance = hInst;
    wc.hIcon = (HICON)LoadImageW(hInst, MAKEINTRESOURCEW(1), IMAGE_ICON, 0, 0, LR_DEFAULTSIZE);
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.lpszClassName = L"TimerMainCls";
    RegisterClassW(&wc);

    WNDCLASSW ws;
    ZeroMemory(&ws, sizeof(ws));
    ws.lpfnWndProc = SetProc;
    ws.hInstance = hInst;
    ws.hIcon = wc.hIcon;
    ws.hCursor = LoadCursor(NULL, IDC_ARROW);
    ws.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
    ws.lpszClassName = L"TimerSetCls";
    RegisterClassW(&ws);

    RECT wa;
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0);
    int x = S.x, y = S.y;
    if (x <= -32000 || y <= -32000) {
        x = wa.left + (wa.right - wa.left - S.w) / 2;
        y = wa.top + 16;
    }
    // WS_EX_TOOLWINDOW：不占任务栏、不出现在 Alt+Tab，托盘常驻
    g_main = CreateWindowExW(WS_EX_LAYERED | WS_EX_TOPMOST | WS_EX_TOOLWINDOW,
        L"TimerMainCls", L"演讲倒计时器",
        WS_POPUP | WS_THICKFRAME | WS_SYSMENU,
        x, y, S.w, S.h, NULL, NULL, hInst, NULL);
    if (!show) show = SW_SHOWNORMAL;
    ShowWindow(g_main, show);
    // 逐像素 alpha 的窗口在首次 UpdateLayeredWindow 前无内容，
    // 必须在这里强制同步绘制一次，否则启动后看不见悬浮屏
    InvalidateRect(g_main, NULL, FALSE);
    UpdateWindow(g_main);

    MSG msg;
    while (GetMessageW(&msg, NULL, 0, 0) > 0) {
        if (g_set && IsDialogMessageW(g_set, &msg)) continue;
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    if (g_slideThread) {
        WaitForSingleObject(g_slideThread, 2000);
        CloseHandle(g_slideThread);
    }
    return (int)msg.wParam;
}
