// Diagnostics: logs file/registry access from the game program, and where it is stuck if no frame appears.
#pragma once
#include <tlhelp32.h>
#include <intrin.h>
static void logf(const char* f, ...);
static unsigned g_frame;
static DWORD g_mainThread;
static decltype(&CreateFileA) oCreateFileA;

static HANDLE WINAPI hCreateFileA(LPCSTR n, DWORD acc, DWORD sh, LPSECURITY_ATTRIBUTES sa, DWORD disp, DWORD fl, HANDLE t) {
    HANDLE h = oCreateFileA(n, acc, sh, sa, disp, fl, t); DWORD e = GetLastError();
    static unsigned lines; static char last[MAX_PATH];
    if ((h == INVALID_HANDLE_VALUE || (acc & GENERIC_WRITE)) && lines < 400 && n && _stricmp(n, last)) {
        lines++; strncpy_s(last, n, _TRUNCATE);
        logf("file %s access 0x%x mode %u -> %s %u", n, acc, disp, h == INVALID_HANDLE_VALUE ? "FAILED" : "ok", h == INVALID_HANDLE_VALUE ? e : 0);
    }
    SetLastError(e); return h;
}
static bool hookImport(const char* fn, void* hook, void** orig) {
    BYTE* b = (BYTE*)GetModuleHandleA(0); auto nt = (IMAGE_NT_HEADERS*)(b + ((IMAGE_DOS_HEADER*)b)->e_lfanew);
    auto dir = nt->OptionalHeader.DataDirectory[1]; if (!dir.VirtualAddress) return false;
    for (auto d = (IMAGE_IMPORT_DESCRIPTOR*)(b + dir.VirtualAddress); d->Name; d++) {
        if (!d->OriginalFirstThunk) continue;
        auto n = (IMAGE_THUNK_DATA*)(b + d->OriginalFirstThunk); auto a = (IMAGE_THUNK_DATA*)(b + d->FirstThunk);
        for (; n->u1.AddressOfData; n++, a++) {
            if (n->u1.Ordinal & IMAGE_ORDINAL_FLAG) continue;
            if (strcmp((char*)((IMAGE_IMPORT_BY_NAME*)(b + n->u1.AddressOfData))->Name, fn)) continue;
            DWORD old; VirtualProtect(a, 4, PAGE_READWRITE, &old); *orig = (void*)a->u1.Function; a->u1.Function = (DWORD)hook; VirtualProtect(a, 4, old, &old); return true;
        }
    }
    return false;
}
static DWORD WINAPI watchdog(void*) {
    BYTE* b = (BYTE*)GetModuleHandleA(0); DWORD size = ((IMAGE_NT_HEADERS*)(b + ((IMAGE_DOS_HEADER*)b)->e_lfanew))->OptionalHeader.SizeOfImage;
    Sleep(8000);
    for (int s = 0; s < 6 && !g_frame; s++, Sleep(700)) {
        HANDLE t = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT, 0, g_mainThread); if (!t) return 0;
        CONTEXT c = {}; c.ContextFlags = CONTEXT_CONTROL; DWORD st[512]; SIZE_T got = 0;
        SuspendThread(t); GetThreadContext(t, &c); ReadProcessMemory(GetCurrentProcess(), (void*)c.Esp, st, sizeof st, &got); ResumeThread(t); CloseHandle(t);
        char line[600]; int n = sprintf_s(line, "stuck at %08x, game addresses on stack:", c.Eip), k = 0;
        for (SIZE_T i = 0; i < got / 4 && k < 24; i++) if (st[i] > (DWORD)b + 0x1000 && st[i] < (DWORD)b + 0x508000 && size) { n += sprintf_s(line + n, sizeof line - n, " %08x", st[i]); k++; }
        logf("%s", line);
    }
    return 0;
}
static void logStack(const char* why) {
    char line[700]; int n = sprintf_s(line, "%s, game addresses on stack:", why), k = 0; DWORD* sp = (DWORD*)_AddressOfReturnAddress();
    MEMORY_BASIC_INFORMATION mi; if (!VirtualQuery(sp, &mi, sizeof mi)) return; DWORD* end = (DWORD*)((BYTE*)mi.BaseAddress + mi.RegionSize);
    for (; sp < end && k < 30; sp++) if (*sp > 0x401000 && *sp < 0x908000) {   // keep only values that follow a call instruction
        BYTE* q = (BYTE*)*sp; if (q[-5] == 0xE8 || (q[-6] == 0xFF && q[-5] == 0x15) || (q[-2] == 0xFF && (q[-1] & 0x38) == 0x10) || (q[-3] == 0xFF && (q[-2] & 0xF8) == 0x50)) { n += sprintf_s(line + n, sizeof line - n, " %08x", *sp); k++; }
    }
    logf("%s", line);
}
static decltype(&ExitProcess) oExitProcess; static decltype(&TerminateProcess) oTerminate; static decltype(&CreateProcessA) oCreateProcess; static decltype(&MessageBoxA) oMsgBox;
static void WINAPI hExitProcess(UINT c) { char s[60]; sprintf_s(s, "ExitProcess(%u)", c); logStack(s); oExitProcess(c); }
static BOOL WINAPI hTerminate(HANDLE h, UINT c) { char s[60]; sprintf_s(s, "TerminateProcess(%p,%u)", h, c); logStack(s); return oTerminate(h, c); }
static BOOL WINAPI hCreateProcess(LPCSTR a, LPSTR b, LPSECURITY_ATTRIBUTES p, LPSECURITY_ATTRIBUTES t, BOOL i, DWORD f, LPVOID e, LPCSTR d, LPSTARTUPINFOA si, LPPROCESS_INFORMATION pi) {
    BOOL r = oCreateProcess(a, b, p, t, i, f, e, d, si, pi); logf("CreateProcess app '%s' cmd '%s' dir '%s' -> %d error %u", a ? a : "", b ? b : "", d ? d : "", r, r ? 0 : GetLastError()); return r; }
static int WINAPI hMsgBox(HWND w, LPCSTR t, LPCSTR c, UINT u) { logf("MessageBox '%s': %s", c ? c : "", t ? t : ""); return oMsgBox(w, t, c, u); }
static LONG CALLBACK onException(EXCEPTION_POINTERS* e) {
    static int n; DWORD c = e->ExceptionRecord->ExceptionCode;
    if ((c >> 30) == 3 && n++ < 8) { char s[120]; sprintf_s(s, "exception 0x%08x at %p (%p)", c, e->ExceptionRecord->ExceptionAddress, e->ExceptionRecord->NumberParameters > 1 ? (void*)e->ExceptionRecord->ExceptionInformation[1] : 0); logStack(s); }
    return EXCEPTION_CONTINUE_SEARCH;
}
static void startDiagnostics() {
    AddVectoredExceptionHandler(1, onException);
    hookImport("ExitProcess", (void*)&hExitProcess, (void**)&oExitProcess); hookImport("TerminateProcess", (void*)&hTerminate, (void**)&oTerminate);
    hookImport("CreateProcessA", (void*)&hCreateProcess, (void**)&oCreateProcess); hookImport("MessageBoxA", (void*)&hMsgBox, (void**)&oMsgBox);
    g_mainThread = GetCurrentThreadId();
    bool a = hookImport("CreateFileA", (void*)&hCreateFileA, (void**)&oCreateFileA);
    logf("diagnostics: file hook %d", a);
    CloseHandle(CreateThread(0, 0, watchdog, 0, 0, 0));
}

// The game reads its root folder from HKLM\Software\Ion Storm\Deus Ex - Invisible War, value ION_ROOT_PC.
// It asks for more access than a normal user has, so without administrator rights it gets no root at all.
// Answer that value with the folder this copy is in, and retry failed opens read-only.
static char g_root[MAX_PATH];
static decltype(&RegOpenKeyExA) oRegOpen; static decltype(&RegCreateKeyExA) oRegCreate; static decltype(&RegQueryValueExA) oRegQuery;
static bool isGameKey(LPCSTR s) { return s && strstr(s, "Ion Storm") != 0; }
static LONG openReadable(HKEY k, LPCSTR s, PHKEY out) {
    LONG r = RegOpenKeyExA(k, s, 0, KEY_READ, out);
    if (r) r = RegOpenKeyExA(HKEY_CURRENT_USER, "Software", 0, KEY_READ, out);   // key missing: any readable handle will do
    return r;
}
static LONG WINAPI hRegOpen(HKEY k, LPCSTR s, DWORD o, REGSAM a, PHKEY out) {
    LONG r = oRegOpen(k, s, o, a, out); if (!isGameKey(s)) return r;
    LONG first = r; if (r) r = openReadable(k, s, out);
    static int told; if (told++ < 3) logf("registry open '%s' access 0x%x -> %ld, now %ld", s, a, first, r); return r;
}
static LONG WINAPI hRegCreate(HKEY k, LPCSTR s, DWORD rs, LPSTR cl, DWORD o, REGSAM a, const LPSECURITY_ATTRIBUTES sa, PHKEY out, LPDWORD disp) {
    LONG r = oRegCreate(k, s, rs, cl, o, a, sa, out, disp); if (!isGameKey(s)) return r;
    LONG first = r; if (r) { r = openReadable(k, s, out); if (!r && disp) *disp = REG_OPENED_EXISTING_KEY; }
    static int told; if (told++ < 3) logf("registry create '%s' access 0x%x -> %ld, now %ld", s, a, first, r); return r;
}
static LONG WINAPI hRegQuery(HKEY k, LPCSTR n, LPDWORD rs, LPDWORD t, LPBYTE d, LPDWORD c) {
    if (!n || _stricmp(n, "ION_ROOT_PC")) return oRegQuery(k, n, rs, t, d, c);
    DWORD need = (DWORD)strlen(g_root) + 1; if (t) *t = REG_SZ;
    LONG r = ERROR_SUCCESS; if (d) { if (!c || *c < need) r = ERROR_MORE_DATA; else memcpy(d, g_root, need); }
    if (c) *c = need; static int told; if (told++ < 3) logf("registry ION_ROOT_PC answered with %s (%ld)", g_root, r); return r;
}
static void startRootRedirect(const char* systemDir) {
    strcpy_s(g_root, systemDir); size_t n = strlen(g_root); if (n) g_root[n - 1] = 0;
    char* s = strrchr(g_root, '\\'); if (s) *s = 0;
    bool a = hookImport("RegOpenKeyExA", (void*)&hRegOpen, (void**)&oRegOpen), b = hookImport("RegCreateKeyExA", (void*)&hRegCreate, (void**)&oRegCreate), c = hookImport("RegQueryValueExA", (void*)&hRegQuery, (void**)&oRegQuery);
    logf("root redirect: open %d create %d query %d", a, b, c);
}