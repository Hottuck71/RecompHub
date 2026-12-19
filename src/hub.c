/* Recomp Hub: one launcher for ResortRecomp (Wii Sports Resort), PartyRecomp (Wii Party), Party9Recomp
   (Mario Party 9), SportsRecomp (Wii Sports), PlayRecomp (Wii Play), MusicRecomp (Wii Music) and VacationRecomp
   (Go Vacation).

   For each game it downloads that recomp's latest release from GitHub, unpacks it into Games\<name> beside
   this program, and builds the game from the player's own disc by running that recomp's own launcher headless
   ("Launcher.exe --test-build <disc>"). Play opens the game's own launcher, which keeps controllers, graphics
   and online rooms.

   Online: "Set up my server for me" runs the relay server (wsr_relay.exe, shipped with every recomp; one relay
   serves every game) hidden on this PC, adds a Windows Firewall rule (Windows asks first), asks the router
   to open the port with UPnP, finds this PC's addresses, and points every installed game at the server.
   "Join a friend's server" points every installed game at someone else's.

   Settings live in RecompHub.ini beside this program. No game code or data is in here or downloaded: each
   recomp release contains none, and the game is built from the player's own disc.

   Updates: at start and every six hours the hub asks GitHub for each installed game's newest release. With
   "Keep games up to date" on (the default), a newer release of a game the hub installed is downloaded and put in
   place by itself, keeping settings, save and build, and the game is then built again from the disc it was built
   from, so the new version is what plays. A game in a folder the player chose only shows that an update is there.

   RecompHub.exe --server   starts the relay hidden (if it isn't running) and exits; used for "start with Windows".

   Build: see build.ps1 (MinGW-w64 gcc). */
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#define COBJMACROS
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <commctrl.h>
#include <commdlg.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <tlhelp32.h>
#include <winhttp.h>
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include <math.h>
#include <stdint.h>
#include <mmsystem.h>
#include <wctype.h>
#include <wincodec.h>

#define HUB_VERSION L"1.10.0"
#define RELAY_PORT 51020
#define RELAY_PORT_S L"51020"
#define FIREWALL_RULE L"Recomp Hub relay"
#define RUN_KEY L"Software\\Microsoft\\Windows\\CurrentVersion\\Run"
#define RUN_VALUE L"RecompHubServer"
#define NEED_GB 20

typedef struct {
    const wchar_t *title, *repo, *github, *blurb;
} Game;

static const Game GAMES[] = { /* in the home screen's order: three to a page */
    {L"Wii Sports", L"SportsRecomp", L"Hottuck71/SportsRecomp",
     L"Tennis, baseball, bowling, golf and boxing for up to four players."},
    {L"Wii Sports Resort", L"ResortRecomp", L"Hottuck71/ResortRecomp",
     L"Wuhu Island's sports: swordplay, bowling, archery, table tennis and more."},
    {L"Wii Play", L"PlayRecomp", L"Hottuck71/PlayRecomp",
     L"Nine quick games: Tanks!, laser hockey, fishing, billiards and more, for one or two players."},
    {L"Wii Music", L"MusicRecomp", L"Hottuck71/MusicRecomp",
     L"Jam on over 60 instruments, conduct an orchestra and ring handbells, for up to four players."},
    {L"Wii Party", L"PartyRecomp", L"Hottuck71/PartyRecomp",
     L"Board games, party modes and minigames for up to four players."},
    {L"Mario Party 9", L"Party9Recomp", L"Hottuck71/Party9Recomp",
     L"Mario Party's boards and minigames for up to four players."},
    {L"Go Vacation", L"VacationRecomp", L"Hottuck71/VacationRecomp",
     L"Kawawii Island's four resorts and their sports and rides, for up to four players."},
};
#define NGAMES 7
#define PER_PAGE 3 /* tiles on each page of the home screen */
#define HOME_PAGES ((NGAMES + PER_PAGE - 1) / PER_PAGE)
#define PAGE_ONLINE NGAMES
#define PAGE_HOME (NGAMES + 1)
#define PAGE_MODS (NGAMES + 2)    /* g_mods_game's mods */
#define PAGE_OPTIONS (NGAMES + 3) /* the hub's look, updates and music */

/* ---- controls ---- */
enum {
    ID_NAV = 100, /* ID_NAV + 0..NGAMES */
    ID_TITLE = 200, ID_BLURB, ID_G1, ID_G2, ID_G3, ID_GETSTATUS, ID_DOWNLOAD, ID_EXISTING, ID_DLPROG,
    ID_ROMLBL, ID_ROM, ID_ROMBROWSE, ID_TOOLLBL, ID_TOOL, ID_TOOLBROWSE, ID_BUILD, ID_BUILDSTATUS, ID_BUILDDETAIL,
    ID_BUILDPROG, ID_PLAY, ID_OPENDIR, ID_PLAYNOTE, ID_UNINSTALL,
    ID_OTITLE = 300, ID_OBLURB, ID_OG1, ID_HOST, ID_STOP, ID_COPY, ID_OSTATUS, ID_AUTOSTART, ID_OG2, ID_JOINLBL,
    ID_JOIN, ID_USEJOIN, ID_JOINNOTE, ID_UNSERVER,
    ID_HEAD = 400, ID_SUBHEAD, ID_AUTOUPDATE, ID_UPDATENOTE,
    ID_MODS = 500, ID_MTITLE, ID_MBLURB, ID_MLIST, ID_MADDFILE, ID_MADDDIR, ID_MREMOVE, ID_MOPEN, ID_MDOLPHIN, ID_MDOLPHINNOTE,
    ID_MPLAY, ID_MSTATUS,
    ID_PTITLE = 600, ID_PLOOKWII, ID_PLOOKCLASSIC, ID_PAUTO, ID_PMUSIC, ID_PMUSICDIR, ID_PARTDIR, ID_PNOTE,
    ID_PFULL,
};
#define WM_JOB_STATUS (WM_APP + 1) /* wParam: 0 game status, 1 build status, 2 online text; lParam: malloc'd text */
#define WM_JOB_PROGRESS (WM_APP + 2) /* wParam: 0..100, or (WPARAM)-1 for "busy, no percentage" */
#define WM_JOB_DONE (WM_APP + 3)
#define WM_UPDATES_CHECKED (WM_APP + 4) /* lParam: malloc'd wchar_t[NGAMES][64], each game's newest version or "" */
#define TIMER_BUILD 1
#define TIMER_UPDATES 2
#define TIMER_CLOCK 3
#define UPDATE_EVERY_MS (6u * 60u * 60u * 1000u)
#define UPDATE_RETRY_MS (2u * 60u * 1000u) /* a game was open when its update was due */

static HWND g_wnd;
static HINSTANCE g_inst;
static HFONT g_font, g_font_big, g_font_head, g_font_small;
static HBRUSH g_white;
static int g_dpi = 96;      /* the size everything is drawn at now: the screen's own, or more in full screen */
static int g_base_dpi = 96; /* the screen's own, for the window */
static int g_page = PAGE_HOME;
static volatile LONG g_busy = 0;
static int g_job_game = -1; /* which game a running job is for */
static int g_prog_id = 0;   /* the progress bar a running job moves */
static wchar_t g_msg[NGAMES][2][600]; /* each game's newest job messages: [0] files, [1] build */
static DWORD g_build_started;
static wchar_t g_dir[MAX_PATH], g_ini[MAX_PATH], g_exe[MAX_PATH];
static wchar_t g_friend_addr[128];
enum { JOB_OTHER, JOB_DOWNLOAD, JOB_BUILD };
static int g_job_kind = JOB_OTHER;
static wchar_t g_latest[NGAMES][64];     /* each game's newest release on GitHub, "v" taken off; "" not known yet */
static volatile LONG g_checking_updates;
static int g_queue[8], g_queue_len;      /* jobs waiting their turn: game * 2 + 0 download, + 1 build */

#define S(x) MulDiv((x), g_dpi, 96)
static HWND ctl(int id) { return GetDlgItem(g_wnd, id); }

/* ---- small text helpers ---- */
static char* to_utf8(const wchar_t* w) {
    int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, NULL, 0, NULL, NULL);
    char* s = malloc(n ? n : 1);
    if (n) WideCharToMultiByte(CP_UTF8, 0, w, -1, s, n, NULL, NULL); else s[0] = 0;
    return s;
}
static wchar_t* from_utf8(const char* s, int len) {
    int n = MultiByteToWideChar(CP_UTF8, 0, s, len, NULL, 0);
    wchar_t* w = malloc((n + 1) * sizeof(wchar_t));
    MultiByteToWideChar(CP_UTF8, 0, s, len, w, n);
    w[n] = 0;
    return w;
}
static wchar_t* wdup_printf(const wchar_t* fmt, ...) {
    va_list a;
    va_start(a, fmt);
    int n = _vscwprintf(fmt, a);
    va_end(a);
    wchar_t* out = malloc((n + 1) * sizeof(wchar_t));
    va_start(a, fmt);
    _vsnwprintf(out, n + 1, fmt, a);
    va_end(a);
    out[n] = 0;
    return out;
}
static void post_text(int where, const wchar_t* fmt, ...) {
    va_list a;
    va_start(a, fmt);
    int n = _vscwprintf(fmt, a);
    va_end(a);
    wchar_t* out = malloc((n + 1) * sizeof(wchar_t));
    va_start(a, fmt);
    _vsnwprintf(out, n + 1, fmt, a);
    va_end(a);
    out[n] = 0;
    PostMessageW(g_wnd, WM_JOB_STATUS, where, (LPARAM)out);
}
static void post_progress(int pct) { PostMessageW(g_wnd, WM_JOB_PROGRESS, (WPARAM)pct, 0); }
static void path_join(wchar_t* out, const wchar_t* a, const wchar_t* b) { _snwprintf(out, MAX_PATH, L"%s\\%s", a, b); out[MAX_PATH - 1] = 0; }
static BOOL file_exists(const wchar_t* p) { DWORD a = GetFileAttributesW(p); return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY); }
static BOOL dir_exists(const wchar_t* p) { DWORD a = GetFileAttributesW(p); return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY); }

/* ---- files and key=value settings (UTF-8, like each recomp's launcher.ini) ---- */
static char* read_file(const wchar_t* path, DWORD* len) {
    HANDLE f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (f == INVALID_HANDLE_VALUE) return NULL;
    DWORD size = GetFileSize(f, NULL), got = 0;
    char* buf = malloc(size + 1);
    ReadFile(f, buf, size, &got, NULL);
    CloseHandle(f);
    buf[got] = 0;
    if (len) *len = got;
    return buf;
}
static BOOL write_file(const wchar_t* path, const char* data, DWORD len) {
    HANDLE f = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    if (f == INVALID_HANDLE_VALUE) return FALSE;
    DWORD put = 0;
    BOOL ok = WriteFile(f, data, len, &put, NULL) && put == len;
    CloseHandle(f);
    return ok;
}
static BOOL ini_get(const wchar_t* file, const char* key, wchar_t* out, int cap) {
    out[0] = 0;
    char* buf = read_file(file, NULL);
    if (!buf) return FALSE;
    size_t klen = strlen(key);
    BOOL found = FALSE;
    for (char* line = buf; *line;) {
        char* end = strchr(line, '\n');
        size_t n = end ? (size_t)(end - line) : strlen(line);
        if (n > klen && !strncmp(line, key, klen) && line[klen] == '=') {
            size_t vlen = n - klen - 1;
            while (vlen && (line[klen + 1 + vlen - 1] == '\r')) vlen--;
            wchar_t* w = from_utf8(line + klen + 1, (int)vlen);
            wcsncpy(out, w, cap - 1);
            out[cap - 1] = 0;
            free(w);
            found = TRUE;
            break;
        }
        if (!end) break;
        line = end + 1;
    }
    free(buf);
    return found;
}
/* Sets key=value, keeping every other line as it was. A NULL value removes the key. */
static BOOL ini_set(const wchar_t* file, const char* key, const wchar_t* value) {
    DWORD len = 0;
    char* buf = read_file(file, &len);
    if (!value && !buf) return TRUE; /* nothing to remove */
    char* v = to_utf8(value ? value : L"");
    size_t klen = strlen(key), cap = len * 2 + strlen(v) + klen + 8; /* room for a CR on every line */
    char* out = malloc(cap);
    size_t at = 0;
    BOOL done = FALSE;
    if (buf) { /* written with Windows line ends, as the recomp launchers write it */
        for (char* line = buf; *line;) {
            char* end = strchr(line, '\n');
            size_t n = end ? (size_t)(end - line) : strlen(line);
            if (n && line[n - 1] == '\r') n--;
            if (n > klen && !strncmp(line, key, klen) && line[klen] == '=') {
                if (!done && value) at += sprintf(out + at, "%s=%s\r\n", key, v);
                done = TRUE;
            } else if (n) {
                memcpy(out + at, line, n);
                at += n;
                out[at++] = '\r';
                out[at++] = '\n';
            }
            if (!end) break;
            line = end + 1;
        }
    }
    if (!done && value) at += sprintf(out + at, "%s=%s\r\n", key, v);
    BOOL ok = write_file(file, out, (DWORD)at);
    free(buf);
    free(v);
    free(out);
    return ok;
}
static void hub_get(const char* key, wchar_t* out, int cap) { ini_get(g_ini, key, out, cap); }
static void hub_set(const char* key, const wchar_t* value) { ini_set(g_ini, key, value); }
static void hub_key(char* out, const char* prefix, int game) {
    char* r = to_utf8(GAMES[game].repo);
    sprintf(out, "%s_%s", prefix, r);
    free(r);
}

/* ---- where each game lives, and how far along it is ---- */
static void game_dir(int i, wchar_t* out) {
    char key[64];
    hub_key(key, "dir", i);
    hub_get(key, out, MAX_PATH);
    if (!out[0]) _snwprintf(out, MAX_PATH, L"%s\\Games\\%s", g_dir, GAMES[i].repo);
}
static BOOL game_file(int i, const wchar_t* name, wchar_t* out) {
    wchar_t d[MAX_PATH];
    game_dir(i, d);
    path_join(out, d, name);
    return file_exists(out);
}
enum { NOT_INSTALLED, INSTALLED, BUILT };
static int game_state(int i) {
    wchar_t p[MAX_PATH], d[MAX_PATH];
    if (!game_file(i, L"Launcher.exe", p)) return NOT_INSTALLED;
    game_dir(i, d);
    path_join(p, d, L"*-Game.exe");
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW(p, &fd);
    if (h == INVALID_HANDLE_VALUE) return INSTALLED;
    FindClose(h);
    return BUILT;
}

/* The installed toolkit's version, from its builder\version.txt (what the game's own launcher builds with). */
static void installed_version(int i, wchar_t* out, int cap) {
    wchar_t p[MAX_PATH];
    out[0] = 0;
    if (game_file(i, L"builder\\version.txt", p)) {
        char* v = read_file(p, NULL);
        if (v) {
            char* a = v;
            if ((unsigned char)a[0] == 0xEF && (unsigned char)a[1] == 0xBB && (unsigned char)a[2] == 0xBF) a += 3;
            char* e = a + strcspn(a, "\r\n \t");
            *e = 0;
            wchar_t* w = from_utf8(a, -1);
            wcsncpy(out, w, cap - 1);
            out[cap - 1] = 0;
            free(w);
            free(v);
        }
    }
    if (!out[0]) {
        char key[64];
        hub_key(key, "version", i);
        hub_get(key, out, cap);
    }
}
/* TRUE when version a ("1.10.0", "v0.2.0") is newer than b. Numbers compare as numbers; a missing part is 0. */
static BOOL version_newer(const wchar_t* a, const wchar_t* b) {
    if (*a == L'v' || *a == L'V') a++;
    if (*b == L'v' || *b == L'V') b++;
    while (*a || *b) {
        long x = wcstol(a, (wchar_t**)&a, 10), y = wcstol(b, (wchar_t**)&b, 10);
        if (x != y) return x > y;
        while (*a && *a != L'.') a++;
        while (*b && *b != L'.') b++;
        if (*a == L'.') a++;
        if (*b == L'.') b++;
    }
    return FALSE;
}
static BOOL update_available(int i) {
    wchar_t have[64];
    if (!g_latest[i][0] || game_state(i) == NOT_INSTALLED) return FALSE;
    installed_version(i, have, 64);
    return !have[0] || version_newer(g_latest[i], have);
}
/* TRUE when the built game is from an older version than the files now installed: an update that still needs
   building (the game's launcher writes the version it built with to game-build.txt). */
static BOOL build_outdated(int i) {
    wchar_t p[MAX_PATH], have[64];
    if (game_state(i) != BUILT || !game_file(i, L"game-build.txt", p)) return FALSE;
    char* b = read_file(p, NULL);
    if (!b) return FALSE;
    b[strcspn(b, "\r\n")] = 0;
    wchar_t* built = from_utf8(b, -1);
    free(b);
    installed_version(i, have, 64);
    BOOL behind = have[0] && wcscmp(built, have) != 0;
    free(built);
    return behind;
}

/* TRUE when the game's folder is the one Recomp Hub made (Games\<recomp>), not one the player chose. */
static BOOL hub_made_folder(int i) {
    wchar_t d[MAX_PATH], mine[MAX_PATH];
    game_dir(i, d);
    _snwprintf(mine, MAX_PATH, L"%s\\Games\\%s", g_dir, GAMES[i].repo);
    return !_wcsicmp(d, mine);
}

/* ---- processes ---- */
/* Runs a command with no window, collecting what it prints. Returns its exit code, or -1 if it didn't start,
   or -2 if it ran past timeout_ms (then it's stopped). */
static int run_hidden(const wchar_t* cmdline, const wchar_t* cwd, char** output, DWORD timeout_ms) {
    SECURITY_ATTRIBUTES sa = {sizeof sa, NULL, TRUE};
    HANDLE rd, wr;
    if (output) *output = NULL;
    if (!CreatePipe(&rd, &wr, &sa, 0)) return -1;
    SetHandleInformation(rd, HANDLE_FLAG_INHERIT, 0);
    STARTUPINFOW si = {sizeof si};
    si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    si.hStdOutput = wr;
    si.hStdError = wr;
    si.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
    PROCESS_INFORMATION pi;
    wchar_t* cmd = _wcsdup(cmdline);
    BOOL started = CreateProcessW(NULL, cmd, NULL, NULL, TRUE, CREATE_NO_WINDOW, NULL, cwd, &si, &pi);
    free(cmd);
    CloseHandle(wr);
    if (!started) { CloseHandle(rd); return -1; }
    size_t cap = 4096, len = 0;
    char* buf = malloc(cap);
    DWORD start = GetTickCount();
    int code = 0;
    for (;;) {
        DWORD avail = 0, got = 0;
        if (PeekNamedPipe(rd, NULL, 0, NULL, &avail, NULL) && avail) {
            if (len + avail + 1 > cap) { cap = (len + avail + 1) * 2; buf = realloc(buf, cap); }
            if (ReadFile(rd, buf + len, avail, &got, NULL)) len += got;
            continue;
        }
        if (WaitForSingleObject(pi.hProcess, 50) == WAIT_OBJECT_0) {
            while (PeekNamedPipe(rd, NULL, 0, NULL, &avail, NULL) && avail) {
                if (len + avail + 1 > cap) { cap = (len + avail + 1) * 2; buf = realloc(buf, cap); }
                if (!ReadFile(rd, buf + len, avail, &got, NULL)) break;
                len += got;
            }
            DWORD ec = 0;
            GetExitCodeProcess(pi.hProcess, &ec);
            code = (int)ec;
            break;
        }
        if (timeout_ms != INFINITE && GetTickCount() - start > timeout_ms) {
            TerminateProcess(pi.hProcess, 1);
            code = -2;
            break;
        }
    }
    buf[len] = 0;
    CloseHandle(rd);
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
    if (output) *output = buf; else free(buf);
    return code;
}
/* Runs a command as administrator (Windows shows its own prompt first) and waits. FALSE if declined or failed. */
static BOOL run_as_admin(const wchar_t* exe, const wchar_t* args) {
    SHELLEXECUTEINFOW se = {sizeof se};
    se.fMask = SEE_MASK_NOCLOSEPROCESS;
    se.lpVerb = L"runas";
    se.lpFile = exe;
    se.lpParameters = args;
    se.nShow = SW_HIDE;
    if (!ShellExecuteExW(&se) || !se.hProcess) return FALSE;
    WaitForSingleObject(se.hProcess, 60000);
    DWORD ec = 1;
    GetExitCodeProcess(se.hProcess, &ec);
    CloseHandle(se.hProcess);
    return ec == 0;
}
static int count_processes(const wchar_t* exe_name, BOOL kill) {
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return 0;
    PROCESSENTRY32W pe = {sizeof pe};
    int n = 0;
    for (BOOL ok = Process32FirstW(snap, &pe); ok; ok = Process32NextW(snap, &pe)) {
        if (_wcsicmp(pe.szExeFile, exe_name)) continue;
        n++;
        if (kill) {
            HANDLE p = OpenProcess(PROCESS_TERMINATE, FALSE, pe.th32ProcessID);
            if (p) { TerminateProcess(p, 0); CloseHandle(p); }
        }
    }
    CloseHandle(snap);
    return n;
}

/* TRUE if a program started from inside dir is running (a game's launcher, or the game itself). */
static BOOL running_from(const wchar_t* dir) {
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return FALSE;
    size_t n = wcslen(dir);
    while (n && dir[n - 1] == L'\\') n--;
    PROCESSENTRY32W pe = {sizeof pe};
    BOOL found = FALSE;
    for (BOOL ok = Process32FirstW(snap, &pe); ok && !found; ok = Process32NextW(snap, &pe)) {
        HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pe.th32ProcessID);
        if (!p) continue;
        wchar_t path[MAX_PATH * 2];
        DWORD sz = MAX_PATH * 2;
        if (QueryFullProcessImageNameW(p, 0, path, &sz) && sz > n && !_wcsnicmp(path, dir, n) && path[n] == L'\\') found = TRUE;
        CloseHandle(p);
    }
    CloseHandle(snap);
    return found;
}

/* ---- HTTPS ---- */
/* GETs url. With out_file, streams the body there (progress gets bytes so far and the total, 0 if unknown);
   otherwise returns it in *body. Returns the HTTP status, or 0 if the connection failed. */
static int http_get(const wchar_t* url, const wchar_t* accept, HANDLE out_file, char** body,
                    void (*progress)(ULONGLONG got, ULONGLONG total)) {
    URL_COMPONENTSW uc = {sizeof uc};
    wchar_t host[256], path[2048];
    uc.lpszHostName = host;
    uc.dwHostNameLength = 256;
    uc.lpszUrlPath = path;
    uc.dwUrlPathLength = 2048;
    if (body) *body = NULL;
    if (!WinHttpCrackUrl(url, 0, 0, &uc)) return 0;
    int status = 0;
    HINTERNET s = WinHttpOpen(L"RecompHub/" HUB_VERSION, WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, NULL, NULL, 0);
    if (!s) s = WinHttpOpen(L"RecompHub/" HUB_VERSION, WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, NULL, NULL, 0);
    HINTERNET c = s ? WinHttpConnect(s, host, uc.nPort, 0) : NULL;
    HINTERNET r = c ? WinHttpOpenRequest(c, L"GET", path, NULL, NULL, NULL,
                                         uc.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0) : NULL;
    if (r && accept) {
        wchar_t h[256];
        _snwprintf(h, 256, L"Accept: %s", accept);
        WinHttpAddRequestHeaders(r, h, (DWORD)-1, WINHTTP_ADDREQ_FLAG_ADD);
    }
    if (r && WinHttpSendRequest(r, NULL, 0, NULL, 0, 0, 0) && WinHttpReceiveResponse(r, NULL)) {
        DWORD code = 0, sz = sizeof code;
        WinHttpQueryHeaders(r, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, NULL, &code, &sz, NULL);
        status = (int)code;
        wchar_t lenbuf[32] = L"";
        DWORD lsz = sizeof lenbuf;
        ULONGLONG total = 0, got = 0;
        if (WinHttpQueryHeaders(r, WINHTTP_QUERY_CONTENT_LENGTH, NULL, lenbuf, &lsz, NULL)) total = _wcstoui64(lenbuf, NULL, 10);
        size_t cap = 65536, len = 0;
        char* buf = out_file ? NULL : malloc(cap);
        static char chunk[1 << 16];
        for (;;) {
            DWORD n = 0;
            if (!WinHttpReadData(r, chunk, sizeof chunk, &n)) { status = 0; break; }
            if (!n) break;
            if (out_file) {
                DWORD put = 0;
                if (!WriteFile(out_file, chunk, n, &put, NULL) || put != n) { status = 0; break; }
            } else {
                if (len + n + 1 > cap) { cap = (len + n + 1) * 2; buf = realloc(buf, cap); }
                memcpy(buf + len, chunk, n);
                len += n;
            }
            got += n;
            if (progress) progress(got, total);
        }
        if (buf) { buf[len] = 0; *body = buf; }
    }
    if (r) WinHttpCloseHandle(r);
    if (c) WinHttpCloseHandle(c);
    if (s) WinHttpCloseHandle(s);
    return status;
}

/* ---- finding DolphinTool ---- */
static BOOL search_for(const wchar_t* dir, const wchar_t* name, int depth, wchar_t* out) {
    wchar_t p[MAX_PATH];
    path_join(p, dir, name);
    if (file_exists(p)) { wcscpy(out, p); return TRUE; }
    if (depth <= 0) return FALSE;
    path_join(p, dir, L"*");
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW(p, &fd);
    if (h == INVALID_HANDLE_VALUE) return FALSE;
    BOOL found = FALSE;
    do {
        if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || fd.cFileName[0] == L'.') continue;
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) continue;
        wchar_t sub[MAX_PATH];
        path_join(sub, dir, fd.cFileName);
        found = search_for(sub, name, depth - 1, out);
    } while (!found && FindNextFileW(h, &fd));
    FindClose(h);
    return found;
}
static BOOL find_dolphin_tool(wchar_t* out) {
    wchar_t p[MAX_PATH];
    hub_get("dolphin_tool", p, MAX_PATH);
    if (p[0] && file_exists(p)) { wcscpy(out, p); return TRUE; }
    for (int i = 0; i < NGAMES; i++) { /* a recomp launcher that already knows where it is */
        wchar_t ini[MAX_PATH];
        if (game_file(i, L"launcher.ini", ini) && ini_get(ini, "dolphin_tool", p, MAX_PATH) && file_exists(p)) {
            wcscpy(out, p);
            return TRUE;
        }
    }
    static const int places[] = {CSIDL_PROGRAM_FILES, CSIDL_PROGRAM_FILESX86, CSIDL_LOCAL_APPDATA, CSIDL_DESKTOPDIRECTORY,
                                 CSIDL_PERSONAL, CSIDL_PROFILE};
    for (int k = 0; k < (int)(sizeof places / sizeof places[0]); k++) {
        wchar_t base[MAX_PATH];
        if (FAILED(SHGetFolderPathW(NULL, places[k], NULL, 0, base))) continue;
        int depth = places[k] == CSIDL_PROFILE ? 2 : 3; /* Downloads\dolphin-x\Dolphin-x64 */
        if (places[k] == CSIDL_LOCAL_APPDATA) wcscat(base, L"\\Programs");
        if (search_for(base, L"DolphinTool.exe", depth, out)) {
            hub_set("dolphin_tool", out); /* search once */
            return TRUE;
        }
    }
    return FALSE;
}

/* ---- network helpers ---- */
static BOOL local_ip(wchar_t* out, int cap) {
    WSADATA w;
    WSAStartup(MAKEWORD(2, 2), &w);
    SOCKET s = socket(AF_INET, SOCK_DGRAM, 0);
    struct sockaddr_in a = {0};
    a.sin_family = AF_INET;
    a.sin_port = htons(53);
    a.sin_addr.s_addr = inet_addr("8.8.8.8"); /* connecting a UDP socket sends nothing: it only picks the route */
    BOOL ok = FALSE;
    if (s != INVALID_SOCKET && connect(s, (struct sockaddr*)&a, sizeof a) == 0) {
        struct sockaddr_in me;
        int len = sizeof me;
        if (getsockname(s, (struct sockaddr*)&me, &len) == 0) {
            _snwprintf(out, cap, L"%hs", inet_ntoa(me.sin_addr));
            ok = TRUE;
        }
    }
    if (s != INVALID_SOCKET) closesocket(s);
    return ok;
}
static void base64_utf16(const wchar_t* text, wchar_t* out) {
    static const char* t = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    const unsigned char* b = (const unsigned char*)text;
    size_t n = wcslen(text) * 2, o = 0;
    for (size_t i = 0; i < n; i += 3) {
        unsigned v = b[i] << 16 | (i + 1 < n ? b[i + 1] << 8 : 0) | (i + 2 < n ? b[i + 2] : 0);
        out[o++] = t[v >> 18 & 63];
        out[o++] = t[v >> 12 & 63];
        out[o++] = i + 1 < n ? t[v >> 6 & 63] : L'=';
        out[o++] = i + 2 < n ? t[v & 63] : L'=';
    }
    out[o] = 0;
}
static int run_powershell(const wchar_t* script, char** output, DWORD timeout_ms) {
    size_t n = wcslen(script) * 3 + 16;
    wchar_t* enc = malloc(n * sizeof(wchar_t));
    base64_utf16(script, enc);
    wchar_t* cmd = wdup_printf(L"powershell.exe -NoProfile -NonInteractive -ExecutionPolicy Bypass -EncodedCommand %s", enc);
    int code = run_hidden(cmd, NULL, output, timeout_ms);
    free(enc);
    free(cmd);
    return code;
}

/* ---- the relay server ---- */
static void server_dir(wchar_t* out) { path_join(out, g_dir, L"Server"); }
/* (Not by connecting to the port: a refused connection to this PC takes Windows about 2 seconds.) */
static BOOL relay_running(void) { return count_processes(L"wsr_relay.exe", FALSE) > 0; }
/* Copies wsr_relay.exe from an installed recomp into Server\ (once), so the server doesn't depend on any game. */
static BOOL ensure_relay_exe(wchar_t* exe) {
    wchar_t dir[MAX_PATH];
    server_dir(dir);
    CreateDirectoryW(dir, NULL);
    path_join(exe, dir, L"wsr_relay.exe");
    for (int i = 0; i < NGAMES; i++) { /* every recomp ships the same relay */
        wchar_t src[MAX_PATH];
        if (game_file(i, L"relay\\wsr_relay.exe", src)) {
            if (!file_exists(exe)) CopyFileW(src, exe, FALSE);
            break;
        }
    }
    return file_exists(exe);
}
static BOOL start_relay(void) {
    if (relay_running()) return TRUE;
    wchar_t exe[MAX_PATH], dir[MAX_PATH], log[MAX_PATH];
    if (!ensure_relay_exe(exe)) return FALSE;
    server_dir(dir);
    path_join(log, dir, L"relay-log.txt");
    SECURITY_ATTRIBUTES sa = {sizeof sa, NULL, TRUE};
    HANDLE out = CreateFileW(log, FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_ALWAYS, 0, NULL);
    STARTUPINFOW si = {sizeof si};
    si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    si.hStdOutput = si.hStdError = out;
    PROCESS_INFORMATION pi;
    wchar_t* cmd = wdup_printf(L"\"%s\" " RELAY_PORT_S, exe);
    BOOL ok = CreateProcessW(NULL, cmd, NULL, NULL, TRUE, CREATE_NO_WINDOW | DETACHED_PROCESS, NULL, dir, &si, &pi);
    free(cmd);
    if (out != INVALID_HANDLE_VALUE) CloseHandle(out);
    if (!ok) return FALSE;
    CloseHandle(pi.hThread);
    DWORD exited = WaitForSingleObject(pi.hProcess, 800); /* it exits at once if the port is taken */
    CloseHandle(pi.hProcess);
    return exited == WAIT_TIMEOUT;
}
static BOOL autostart_on(void) {
    wchar_t v[MAX_PATH * 2];
    DWORD sz = sizeof v;
    return RegGetValueW(HKEY_CURRENT_USER, RUN_KEY, RUN_VALUE, RRF_RT_REG_SZ, NULL, v, &sz) == ERROR_SUCCESS;
}
static void set_autostart(BOOL on) {
    if (on) {
        wchar_t* v = wdup_printf(L"\"%s\" --server", g_exe);
        RegSetKeyValueW(HKEY_CURRENT_USER, RUN_KEY, RUN_VALUE, REG_SZ, v, (DWORD)((wcslen(v) + 1) * sizeof(wchar_t)));
        free(v);
    } else {
        RegDeleteKeyValueW(HKEY_CURRENT_USER, RUN_KEY, RUN_VALUE);
    }
}
/* Points every installed game's launcher at a relay. Returns how many games were set. */
static int point_games_at(const wchar_t* addr) {
    int n = 0;
    for (int i = 0; i < NGAMES; i++) {
        wchar_t ini[MAX_PATH], exe[MAX_PATH];
        if (!game_file(i, L"Launcher.exe", exe)) continue;
        game_file(i, L"launcher.ini", ini);
        if (ini_set(ini, "relay", addr)) n++;
    }
    return n;
}

/* ================= jobs (each runs on its own thread) ================= */
static ULONGLONG g_last_pct = 999;
static void on_download_progress(ULONGLONG got, ULONGLONG total) {
    if (!total) return;
    ULONGLONG pct = got * 100 / total;
    if (pct == g_last_pct) return;
    g_last_pct = pct;
    post_progress((int)pct);
    post_text(0, L"Downloading... %llu of %llu MB", got >> 20, total >> 20);
}
/* Finds "key": "value" pairs in GitHub's JSON without a JSON library: the release's tag and its .zip. */
static BOOL find_release_zip(const char* json, wchar_t* url, wchar_t* tag) {
    url[0] = tag[0] = 0;
    const char* t = strstr(json, "\"tag_name\"");
    if (t && (t = strchr(t + 10, '"'))) {
        const char* e = strchr(t + 1, '"');
        if (e) { wchar_t* w = from_utf8(t + 1, (int)(e - t - 1)); wcsncpy(tag, w, 63); tag[63] = 0; free(w); }
    }
    for (const char* p = json; (p = strstr(p, "\"browser_download_url\"")); p++) {
        const char* q = strchr(p + 22, '"');
        if (!q) break;
        const char* e = strchr(q + 1, '"');
        if (!e) break;
        if (e - q > 5 && !strncmp(e - 4, ".zip", 4)) {
            wchar_t* w = from_utf8(q + 1, (int)(e - q - 1));
            wcsncpy(url, w, 2047);
            url[2047] = 0;
            free(w);
            return TRUE;
        }
    }
    return FALSE;
}
static BOOL remove_tree(const wchar_t* dir) {
    if (!dir_exists(dir)) return TRUE;
    wchar_t* from = calloc(wcslen(dir) + 2, sizeof(wchar_t)); /* double-terminated */
    wcscpy(from, dir);
    SHFILEOPSTRUCTW op = {0};
    op.wFunc = FO_DELETE;
    op.pFrom = from;
    op.fFlags = FOF_NO_UI;
    int r = SHFileOperationW(&op);
    free(from);
    return r == 0;
}
/* The folder in an unpacked release that holds Launcher.exe: the folder itself, or its one subfolder. */
static BOOL release_root(const wchar_t* unpacked, wchar_t* out) {
    wchar_t p[MAX_PATH];
    path_join(p, unpacked, L"Launcher.exe");
    if (file_exists(p)) { wcscpy(out, unpacked); return TRUE; }
    path_join(p, unpacked, L"*");
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW(p, &fd);
    BOOL found = FALSE;
    if (h == INVALID_HANDLE_VALUE) return FALSE;
    do {
        if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || fd.cFileName[0] == L'.') continue;
        wchar_t sub[MAX_PATH], l[MAX_PATH];
        path_join(sub, unpacked, fd.cFileName);
        path_join(l, sub, L"Launcher.exe");
        if (file_exists(l)) { wcscpy(out, sub); found = TRUE; }
    } while (!found && FindNextFileW(h, &fd));
    FindClose(h);
    return found;
}

static DWORD WINAPI download_job(LPVOID arg) {
    int i = (int)(INT_PTR)arg;
    const Game* g = &GAMES[i];
    wchar_t api[256], url[2048], tag[64], games[MAX_PATH], zip[MAX_PATH], unpack[MAX_PATH], root[MAX_PATH], target[MAX_PATH];
    char* json = NULL;
    post_progress(-1);
    post_text(0, L"Asking GitHub for the newest %s...", g->repo);
    _snwprintf(api, 256, L"https://api.github.com/repos/%s/releases/latest", g->github);
    int status = http_get(api, L"application/vnd.github+json", NULL, &json, NULL);
    if (status != 200 || !json || !find_release_zip(json, url, tag)) {
        post_text(0, status ? L"GitHub didn't list a release for %s (HTTP %d)." : L"Couldn't reach GitHub. Check your internet connection.", g->repo, status);
        free(json);
        goto done;
    }
    free(json);

    game_dir(i, target);
    path_join(games, g_dir, L"Games");
    CreateDirectoryW(games, NULL);
    ULARGE_INTEGER free_bytes;
    if (GetDiskFreeSpaceExW(games, &free_bytes, NULL, NULL) && free_bytes.QuadPart < (ULONGLONG)NEED_GB << 30)
        post_text(1, L"Heads up: this drive has %llu GB free. Building a game needs about %d GB.", free_bytes.QuadPart >> 30, NEED_GB);

    _snwprintf(zip, MAX_PATH, L"%s\\%s-download.zip", games, g->repo);
    HANDLE f = CreateFileW(zip, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_TEMPORARY, NULL);
    if (f == INVALID_HANDLE_VALUE) { post_text(0, L"Couldn't write to %s.", games); goto done; }
    g_last_pct = 999;
    post_text(0, L"Downloading %s %s...", g->repo, tag);
    status = http_get(url, L"application/octet-stream", f, NULL, on_download_progress);
    CloseHandle(f);
    if (status != 200) { post_text(0, L"The download stopped (HTTP %d). Try again.", status); DeleteFileW(zip); goto done; }

    post_progress(-1);
    post_text(0, L"Unpacking...");
    _snwprintf(unpack, MAX_PATH, L"%s\\_unpack_%s", games, g->repo);
    remove_tree(unpack);
    CreateDirectoryW(unpack, NULL);
    wchar_t sys[MAX_PATH];
    GetSystemDirectoryW(sys, MAX_PATH);
    wchar_t* cmd = wdup_printf(L"\"%s\\tar.exe\" -xf \"%s\" -C \"%s\"", sys, zip, unpack);
    int code = run_hidden(cmd, NULL, NULL, INFINITE);
    free(cmd);
    if (code != 0 || !release_root(unpack, root)) {
        post_text(0, L"Couldn't unpack the download (tar exit code %d).", code);
        goto cleanup;
    }

    /* Into place. An update copies over the old folder, keeping its settings, save and build. */
    wchar_t old_ini[MAX_PATH];
    path_join(old_ini, target, L"launcher.ini");
    BOOL keep_ini = file_exists(old_ini);
    if (!dir_exists(target) && MoveFileW(root, target)) {
        code = 0;
    } else {
        cmd = wdup_printf(L"robocopy \"%s\" \"%s\" /E /MOVE /R:1 /W:1 /NFL /NDL /NJH /NJS /NP%s", root, target,
                          keep_ini ? L" /XF launcher.ini" : L"");
        code = run_hidden(cmd, NULL, NULL, INFINITE);
        free(cmd);
        code = code < 8 ? 0 : code;
    }
    if (code) { post_text(0, L"Couldn't move the files into %s (robocopy %d).", target, code); goto cleanup; }
    char key[64];
    hub_key(key, "dir", i);
    hub_set(key, target);
    hub_key(key, "version", i);
    const wchar_t* ver = tag[0] == L'v' ? tag + 1 : tag; /* "v0.1.0" -> "0.1.0", as release.txt has it */
    hub_set(key, ver);
    post_text(0, L"Installed %s %s.", g->repo, ver);
    post_text(1, L"Next: pick your disc image and press Build.");
cleanup:
    remove_tree(unpack);
    DeleteFileW(zip);
done:
    post_progress(0);
    PostMessageW(g_wnd, WM_JOB_DONE, 0, 0);
    return 0;
}

/* Asks GitHub for each installed game's newest release. It changes nothing: the window decides what to do. */
static DWORD WINAPI check_updates_job(LPVOID arg) {
    (void)arg;
    wchar_t(*found)[64] = calloc(NGAMES, sizeof *found);
    for (int i = 0; i < NGAMES; i++) {
        if (game_state(i) == NOT_INSTALLED) continue;
        wchar_t api[256], url[2048], tag[64];
        char* json = NULL;
        _snwprintf(api, 256, L"https://api.github.com/repos/%s/releases/latest", GAMES[i].github);
        if (http_get(api, L"application/vnd.github+json", NULL, &json, NULL) == 200 && json && find_release_zip(json, url, tag))
            wcscpy(found[i], tag[0] == L'v' ? tag + 1 : tag);
        free(json);
    }
    PostMessageW(g_wnd, WM_UPDATES_CHECKED, 0, (LPARAM)found);
    InterlockedExchange(&g_checking_updates, 0);
    return 0;
}
static void check_updates(void) {
    if (InterlockedCompareExchange(&g_checking_updates, 1, 0)) return;
    HANDLE t = CreateThread(NULL, 0, check_updates_job, NULL, 0, NULL);
    if (t) CloseHandle(t); else g_checking_updates = 0;
}
static BOOL auto_update_on(void) {
    wchar_t v[8];
    hub_get("auto_update", v, 8);
    return wcscmp(v, L"0") != 0;
}

typedef struct { int game; wchar_t rom[MAX_PATH], tool[MAX_PATH]; } BuildArgs;
static DWORD WINAPI build_job(LPVOID arg) {
    BuildArgs* a = arg;
    wchar_t dir[MAX_PATH], launcher[MAX_PATH], ini[MAX_PATH];
    game_dir(a->game, dir);
    game_file(a->game, L"Launcher.exe", launcher);
    game_file(a->game, L"launcher.ini", ini);
    if (a->tool[0]) ini_set(ini, "dolphin_tool", a->tool);
    post_progress(-1);
    post_text(1, L"Building. This takes 30 minutes or more; you can leave it running.");
    wchar_t* cmd = wdup_printf(L"\"%s\" --test-build \"%s\"", launcher, a->rom);
    char* out = NULL;
    int code = run_hidden(cmd, dir, &out, INFINITE);
    free(cmd);
    wchar_t* said = from_utf8(out ? out : "", -1);
    for (size_t n = wcslen(said); n && (said[n - 1] == L'\n' || said[n - 1] == L'\r'); n--) said[n - 1] = 0;
    DWORD mins = (GetTickCount() - g_build_started) / 60000;
    if (code == 0 && game_state(a->game) == BUILT)
        post_text(1, L"Built in %lu min. Press Play!", mins);
    else if (code == -1)
        post_text(1, L"Couldn't start %s.", launcher);
    else
        post_text(1, L"%s", said[0] ? said : L"The build stopped. See build-log.txt in the game's folder.");
    free(said);
    free(out);
    free(a);
    post_progress(0);
    PostMessageW(g_wnd, WM_JOB_DONE, 0, 0);
    return 0;
}

static DWORD WINAPI host_job(LPVOID arg) {
    (void)arg;
    wchar_t exe[MAX_PATH], ip[64] = L"", pub[64] = L"";
    post_progress(-1);
    post_text(2, L"Starting your server...");
    if (!ensure_relay_exe(exe)) {
        post_text(2, L"Install any one of the games first: the server program comes with it.");
        goto done;
    }
    if (!start_relay()) {
        post_text(2, L"The server didn't start. Something else may be using port " RELAY_PORT_S L".\r\nSee Server\\relay-log.txt.");
        goto done;
    }

    /* Windows Firewall: friends' connections come in on this port. */
    post_text(2, L"Server running. Allowing it through Windows Firewall (Windows will ask)...");
    wchar_t* check = wdup_printf(L"netsh advfirewall firewall show rule name=\"%s\"", FIREWALL_RULE);
    BOOL have_rule = run_hidden(check, NULL, NULL, 15000) == 0;
    free(check);
    BOOL firewall_ok = have_rule;
    if (!have_rule) {
        wchar_t* args = wdup_printf(L"advfirewall firewall add rule name=\"%s\" dir=in action=allow protocol=TCP localport=" RELAY_PORT_S, FIREWALL_RULE);
        firewall_ok = run_as_admin(L"netsh.exe", args);
        free(args);
    }

    local_ip(ip, 64);

    /* The router: ask it over UPnP to forward the port to this PC. */
    post_text(2, L"Asking your router to open port " RELAY_PORT_S L"...");
    BOOL upnp_ok = FALSE;
    wchar_t router[64] = L"";
    if (ip[0]) {
        /* Prints the router's address ("GW=..."), for telling the player where its settings are, then asks for the
           port. Windows' UPnP helper can say yes without the router having done anything, so it only counts if
           the router then lists the rule, which the script reports as a line of its own: "RESULT=MAPPED". */
        wchar_t* script = wdup_printf(
            L"$ErrorActionPreference='Stop';$ProgressPreference='SilentlyContinue';\n"
            L"try{'GW='+(Get-NetRoute -DestinationPrefix 0.0.0.0/0|Sort-Object RouteMetric|Select-Object -First 1).NextHop}catch{}\n"
            L"try{$c=(New-Object -ComObject HNetCfg.NATUPnP).StaticPortMappingCollection}catch{'RESULT=NOUPNP';exit}\n"
            L"if($c -eq $null){'RESULT=NOUPNP';exit}\n"
            L"try{$c.Remove(%d,'TCP')}catch{}\n"
            L"try{$null=$c.Add(%d,'TCP',%d,'%s',$true,'Recomp Hub relay')}catch{'RESULT=REFUSED';exit}\n"
            L"$c=(New-Object -ComObject HNetCfg.NATUPnP).StaticPortMappingCollection\n"
            L"$found=$false;if($c){foreach($m in $c){if($m.ExternalPort -eq %d -and $m.Protocol -eq 'TCP' -and $m.InternalClient -eq '%s'){$found=$true}}}\n"
            L"if($found){'RESULT=MAPPED'}else{'RESULT=NOTLISTED'}\n",
            RELAY_PORT, RELAY_PORT, RELAY_PORT, ip, RELAY_PORT, ip);
        char* out = NULL;
        int code = run_powershell(script, &out, 45000);
        upnp_ok = code == 0 && out && (!strncmp(out, "RESULT=MAPPED\r\n", 15) || strstr(out, "\nRESULT=MAPPED\r\n"));
        wchar_t sdir[MAX_PATH], log[MAX_PATH];
        server_dir(sdir);
        path_join(log, sdir, L"upnp-log.txt"); /* what the router said, for anyone working out why */
        if (out) write_file(log, out, (DWORD)strlen(out));
        const char* gw = out ? strstr(out, "GW=") : NULL;
        if (gw) {
            int n = 0;
            for (gw += 3; n < 63 && (isdigit((unsigned char)gw[n]) || gw[n] == '.'); n++) router[n] = gw[n];
            router[n] = 0;
        }
        free(out);
        free(script);
    }

    post_text(2, L"Finding your internet address...");
    char* body = NULL;
    if (http_get(L"https://api.ipify.org", NULL, NULL, &body, NULL) == 200 && body) {
        wchar_t* w = from_utf8(body, -1);
        wcsncpy(pub, w, 63);
        pub[63] = 0;
        for (wchar_t* c = pub; *c; c++) if (!iswdigit(*c) && *c != L'.' && *c != L':' && !iswxdigit(*c)) { *c = 0; break; }
        free(w);
    }
    free(body);

    int set = ip[0] ? point_games_at(ip) : 0;
    wcsncpy(g_friend_addr, pub[0] ? pub : ip, 127);
    /* Most important first: the box shows about eight lines before it scrolls. */
    wchar_t router_text[400];
    if (upnp_ok)
        _snwprintf(router_text, 400, L"Router: port " RELAY_PORT_S L" opened automatically.");
    else
        _snwprintf(router_text, 400,
                   L"Router: it didn't open port " RELAY_PORT_S L" (UPnP is probably off in the router). People on your Wi-Fi can "
                   L"play already. For friends in other houses, open your router's settings%s%s%s and either turn on UPnP "
                   L"and press Set up again, or forward TCP port " RELAY_PORT_S L" to %s.",
                   router[0] ? L" (http://" : L"", router, router[0] ? L")" : L"", ip[0] ? ip : L"this PC");
    post_text(2,
              L"Your server is running. %d installed game(s) now use it.\r\n"
              L"Friends in other houses type:   %s\r\n"
              L"People on your Wi-Fi type:   %s\r\n"
              L"Then open a game, go to Online, press Host, and send your friends the room code.\r\n\r\n"
              L"Windows Firewall: %s\r\n%s",
              set, pub[0] ? pub : L"(couldn't find it)", ip[0] ? ip : L"(couldn't find it)",
              firewall_ok ? L"allowed." : L"not allowed yet. Press Set up again and say Yes when Windows asks.",
              router_text);
done:
    post_progress(0);
    PostMessageW(g_wnd, WM_JOB_DONE, 0, 0);
    return 0;
}

/* Deletes a game's folder (one Recomp Hub made) and forgets it. */
static DWORD WINAPI uninstall_job(LPVOID arg) {
    int i = (int)(INT_PTR)arg;
    wchar_t d[MAX_PATH];
    char key[64];
    game_dir(i, d);
    post_progress(-1);
    post_text(0, L"Uninstalling %s...", GAMES[i].title);
    remove_tree(d);
    if (dir_exists(d)) {
        post_text(0, L"Some files in %s couldn't be deleted. Close anything using them and press Uninstall again.", d);
    } else {
        hub_key(key, "dir", i);
        hub_set(key, NULL);
        hub_key(key, "version", i);
        hub_set(key, NULL);
        post_text(0, L"%s is uninstalled. Your disc image wasn't touched.", GAMES[i].title);
    }
    post_progress(0);
    PostMessageW(g_wnd, WM_JOB_DONE, 0, 0);
    return 0;
}

/* Undoes "Set up my server": the relay, starting at sign-in, the router port, the firewall rule, Server\, and
   games pointed at this PC. Joining a friend's server is untouched. */
static DWORD WINAPI remove_server_job(LPVOID arg) {
    (void)arg;
    wchar_t ip[64] = L"", dir[MAX_PATH], lines[1200] = L"";
    post_progress(-1);
    post_text(2, L"Uninstalling your server...");
    count_processes(L"wsr_relay.exe", TRUE);
    Sleep(300);
    wcscat(lines, relay_running() ? L"Server: still running (end wsr_relay.exe in Task Manager).\r\n" : L"Server: stopped.\r\n");
    set_autostart(FALSE);
    wcscat(lines, L"Starting at sign-in: off.\r\n");

    /* The router: remove the port rule, only if it's the one Recomp Hub added. */
    post_text(2, L"Asking your router to close port " RELAY_PORT_S L"...");
    char* out = NULL;
    run_powershell(
        L"$ErrorActionPreference='Stop';$ProgressPreference='SilentlyContinue'\n"
        L"try{$c=(New-Object -ComObject HNetCfg.NATUPnP).StaticPortMappingCollection}catch{'RESULT=NONE';exit}\n"
        L"if($c -eq $null){'RESULT=NONE';exit}\n"
        L"$m=$false;foreach($x in $c){if($x.ExternalPort -eq " RELAY_PORT_S L" -and $x.Protocol -eq 'TCP' -and $x.Description -eq 'Recomp Hub relay'){$m=$true}}\n"
        L"if(-not $m){'RESULT=NONE';exit}\n"
        L"try{$c.Remove(" RELAY_PORT_S L",'TCP');'RESULT=REMOVED'}catch{'RESULT=FAILED'}\n",
        &out, 45000);
    wcscat(lines, out && strstr(out, "RESULT=REMOVED") ? L"Router: port " RELAY_PORT_S L" closed.\r\n"
                  : out && strstr(out, "RESULT=FAILED") ? L"Router: it wouldn't close port " RELAY_PORT_S L"; remove it in your router's settings.\r\n"
                  : L"Router: nothing to close.\r\n");
    free(out);

    /* Windows Firewall: removing the rule needs administrator rights, so Windows asks. */
    wchar_t* check = wdup_printf(L"netsh advfirewall firewall show rule name=\"%s\"", FIREWALL_RULE);
    BOOL have_rule = run_hidden(check, NULL, NULL, 15000) == 0;
    free(check);
    if (have_rule) {
        post_text(2, L"Removing the Windows Firewall rule (Windows will ask)...");
        wchar_t* args = wdup_printf(L"advfirewall firewall delete rule name=\"%s\"", FIREWALL_RULE);
        BOOL ok = run_as_admin(L"netsh.exe", args);
        free(args);
        wcscat(lines, ok ? L"Windows Firewall: rule removed.\r\n"
                         : L"Windows Firewall: rule NOT removed (Windows didn't get a Yes). Press Uninstall server again.\r\n");
    } else {
        wcscat(lines, L"Windows Firewall: no rule to remove.\r\n");
    }

    /* Games pointed at this PC's server go back to their own setting. */
    local_ip(ip, 64);
    int unset = 0;
    for (int i = 0; i < NGAMES; i++) {
        wchar_t ini[MAX_PATH], exe[MAX_PATH], v[128];
        if (!game_file(i, L"Launcher.exe", exe)) continue;
        game_file(i, L"launcher.ini", ini);
        ini_get(ini, "relay", v, 128);
        if (v[0] && ((ip[0] && !_wcsicmp(v, ip)) || !_wcsicmp(v, L"127.0.0.1") || !_wcsicmp(v, L"localhost"))) {
            ini_set(ini, "relay", NULL);
            unset++;
        }
    }
    wchar_t games_line[160];
    _snwprintf(games_line, 160, L"Games that used this server: %d set back.\r\n", unset);
    wcscat(lines, games_line);

    server_dir(dir);
    remove_tree(dir);
    wcscat(lines, dir_exists(dir) ? L"Server folder: couldn't delete all of it.\r\n" : L"Server folder: deleted.\r\n");
    g_friend_addr[0] = 0;
    post_text(2, L"Your server is uninstalled.\r\n\r\n%sJoining a friend's server still works.", lines);
    post_progress(0);
    PostMessageW(g_wnd, WM_JOB_DONE, 0, 0);
    return 0;
}

#include "look.c" /* the home screen, the tiles, and menu music */
static BOOL pick_file(const wchar_t* filter, wchar_t* out);
static BOOL pick_folder(wchar_t* out);
#include "modhub.c" /* mods, and playing in Dolphin */

static void go_back(void) { go_page(g_page == PAGE_MODS ? g_mods_game : PAGE_HOME); }

/* Play: the game's own launcher, or Dolphin when the game's Mods page says so. */
static void play_game(int i) {
    if (dolphin_mode(i)) {
        wchar_t* why = play_with_dolphin(i);
        if (why) {
            MessageBoxW(g_wnd, why, L"Recomp Hub", MB_ICONWARNING);
            free(why);
            return;
        }
        SetWindowTextW(ctl(ID_MSTATUS), L"Dolphin is running. Your save comes back to the recomp when it closes.");
    } else {
        wchar_t d[MAX_PATH], exe[MAX_PATH];
        game_dir(i, d);
        path_join(exe, d, L"Launcher.exe");
        ShellExecuteW(g_wnd, L"open", exe, NULL, d, SW_SHOWNORMAL);
    }
    g_music_away = TRUE; /* quiet while the game plays; back on when the hub is used again */
    music_pause();
}

/* ================= the window ================= */
/* Each control's place in the layout and its font, so they can be put again at another size. */
typedef struct { HWND h; int x, y, w, h_; HFONT* font; } Placed;
static Placed g_placed[96];
static int g_nplaced;
static HWND add(const wchar_t* cls, const wchar_t* text, DWORD style, int x, int y, int w, int h, int id, HFONT* font) {
    HWND c = CreateWindowExW(0, cls, text, WS_CHILD | style, g_ox + S(x), g_oy + S(y), S(w), S(h), g_wnd, (HMENU)(INT_PTR)id, g_inst, NULL);
    if (!font) font = &g_font;
    SendMessageW(c, WM_SETFONT, (WPARAM)*font, TRUE);
    if (g_nplaced < (int)(sizeof g_placed / sizeof *g_placed)) g_placed[g_nplaced++] = (Placed){c, x, y, w, h, font};
    return c;
}
static const struct { const wchar_t* t; int w; } MOD_COLS[] = {{L"Mod", 160}, {L"What's in it", 206}, {L"Plays in", 168}};
static void place_controls(void) {
    for (int i = 0; i < g_nplaced; i++) {
        Placed* p = &g_placed[i];
        SendMessageW(p->h, WM_SETFONT, (WPARAM)*p->font, FALSE);
        SetWindowPos(p->h, NULL, g_ox + S(p->x), g_oy + S(p->y), S(p->w), S(p->h_), SWP_NOZORDER | SWP_NOACTIVATE);
    }
    for (int k = 0; k < 3; k++) ListView_SetColumnWidth(ctl(ID_MLIST), k, S(MOD_COLS[k].w));
    /* the list's tick boxes */
    int s = S(16);
    HIMAGELIST il = ImageList_Create(s, s, ILC_COLOR32, 2, 0);
    BITMAPINFO bi = {{sizeof(BITMAPINFOHEADER), s, -s, 1, 32, BI_RGB, 0, 0, 0, 0, 0}};
    for (int on = 0; il && on < 2; on++) {
        void* px;
        HBITMAP b = CreateDIBSection(NULL, &bi, DIB_RGB_COLORS, &px, NULL, 0);
        if (!b) break;
        Canvas c = {s, s, px, 0, 0};
        memset(px, 255, (size_t)s * s * 4);
        draw_check(&c, fs(1.5f), fs(1.5f), fs(13), on, FALSE, FALSE);
        for (int i = 0; i < s * s; i++) c.px[i] |= 0xFF000000u;
        ImageList_Add(il, b, NULL);
        DeleteObject(b);
    }
    if (il) { /* none for a moment, as a list's rows only shrink once the bigger boxes are gone */
        HIMAGELIST old = ListView_SetImageList(ctl(ID_MLIST), NULL, LVSIL_STATE);
        if (old) ImageList_Destroy(old);
        SendMessageW(ctl(ID_MLIST), WM_SETFONT, (WPARAM)g_font, FALSE);
        ListView_SetImageList(ctl(ID_MLIST), il, LVSIL_STATE);
        SendMessageW(ctl(ID_MLIST), WM_SETFONT, (WPARAM)g_font, TRUE);
    }
}
/* Draws a tick box or radio button whole, when the layout is bigger than the screen's own size (theirs stay small). */
static LRESULT paint_check(const NMCUSTOMDRAW* d) {
    HWND b = d->hdr.hwndFrom;
    LONG_PTR type = GetWindowLongPtrW(b, GWL_STYLE) & BS_TYPEMASK;
    if (g_dpi == g_base_dpi || (type != BS_AUTOCHECKBOX && type != BS_AUTORADIOBUTTON)) return CDRF_DODEFAULT;
    if (d->dwDrawStage != CDDS_PREPAINT) return CDRF_DODEFAULT;
    RECT r = d->rc;
    GetClientRect(b, &r);
    BITMAPINFO bi = {{sizeof(BITMAPINFOHEADER), r.right, -r.bottom, 1, 32, BI_RGB, 0, 0, 0, 0, 0}};
    void* px;
    HBITMAP bmp = CreateDIBSection(d->hdc, &bi, DIB_RGB_COLORS, &px, NULL, 0);
    if (!bmp) return CDRF_DODEFAULT;
    memset(px, 255, (size_t)r.right * r.bottom * 4);
    Canvas c = {r.right, r.bottom, px, 0, 0};
    draw_check(&c, fs(1), (r.bottom - fs(13)) / 2, fs(13), SendMessageW(b, BM_GETCHECK, 0, 0) == BST_CHECKED, type == BS_AUTORADIOBUTTON, (d->uItemState & CDIS_HOT) != 0);
    HDC mem = CreateCompatibleDC(d->hdc);
    HGDIOBJ old = SelectObject(mem, bmp);
    wchar_t text[160];
    GetWindowTextW(b, text, 160);
    SetBkMode(mem, TRANSPARENT);
    text_in(mem, text, S(19), 0, r.right - S(19), r.bottom, g_font, RGB(20, 20, 20), DT_VCENTER | DT_SINGLELINE);
    if ((d->uItemState & CDIS_FOCUS) && !(SendMessageW(b, WM_QUERYUISTATE, 0, 0) & UISF_HIDEFOCUS)) {
        RECT f = {S(17), 1, S(17), r.bottom - 1};
        SIZE sz;
        GetTextExtentPoint32W(mem, text, (int)wcslen(text), &sz);
        f.right = S(21) + sz.cx;
        SetTextColor(mem, 0);
        DrawFocusRect(mem, &f);
    }
    BitBlt(d->hdc, 0, 0, r.right, r.bottom, mem, 0, 0, SRCCOPY);
    SelectObject(mem, old);
    DeleteDC(mem);
    DeleteObject(bmp);
    return CDRF_SKIPDEFAULT;
}

static void make_fonts(void) { /* at the size g_dpi says */
    static const struct { HFONT* f; int size, weight, underline; const wchar_t* face; } k[] = {
        {&g_font, 14, FW_NORMAL, 0, L"Segoe UI"}, {&g_font_small, 12, FW_NORMAL, 0, L"Segoe UI"},
        {&g_font_big, 24, FW_SEMIBOLD, 0, L"Segoe UI"}, {&g_font_head, 26, FW_BOLD, 0, L"Segoe UI"},
        {&g_font_heading, 30, FW_NORMAL, 0, L"Segoe UI"}, {&g_font_pill, 22, FW_BOLD, 0, L"Segoe UI"},
        {&g_font_sym, 22, FW_NORMAL, 0, L"Segoe UI Symbol"}, {&g_font_section, 14, FW_SEMIBOLD, 0, L"Segoe UI"},
        {&g_font_link, 12, FW_NORMAL, 1, L"Segoe UI"}, {&g_font_clock, 40, FW_LIGHT, 0, L"Segoe UI Light"},
        {&g_font_date, 21, FW_NORMAL, 0, L"Segoe UI"}};
    for (size_t i = 0; i < sizeof k / sizeof *k; i++)
        *k[i].f = CreateFontW(-S(k[i].size), 0, 0, 0, k[i].weight, 0, k[i].underline, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, k[i].face);
}

/* Draws everything at the size that suits a w x h window: in full screen the layout grows to fill it, centred, with the
   background running on to the edges; as a window it's the screen's own size. */
static void fit_layout(int w, int h) {
    int dpi = g_base_dpi, ox = 0, oy = 0;
    if (g_full) {
        int a = w * 96 / CLIENT_W, b = h * 96 / CLIENT_H;
        dpi = a < b ? a : b;
        if (dpi < 48) dpi = 48;
        ox = (w - MulDiv(CLIENT_W, dpi, 96)) / 2;
        oy = (h - MulDiv(CLIENT_H, dpi, 96)) / 2;
    }
    if (dpi != g_dpi) {
        HFONT old[] = {g_font, g_font_small, g_font_big, g_font_head, g_font_heading, g_font_pill, g_font_sym, g_font_section, g_font_link, g_font_clock, g_font_date};
        g_dpi = dpi;
        make_fonts();
        g_ox = ox;
        g_oy = oy;
        place_controls();
        for (size_t i = 0; i < sizeof old / sizeof *old; i++) DeleteObject(old[i]); /* the controls have the new ones now */
    } else if (ox != g_ox || oy != g_oy) {
        g_ox = ox;
        g_oy = oy;
        place_controls();
    }
    layout_hits();
}
#define WINDOW_STYLE (WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_MAXIMIZEBOX | WS_CLIPCHILDREN)
static void fill_screen(void) { /* the screen the window is on */
    MONITORINFO mi = {sizeof mi};
    GetMonitorInfoW(MonitorFromWindow(g_wnd, MONITOR_DEFAULTTONEAREST), &mi);
    RECT r = mi.rcMonitor;
    fit_layout(r.right - r.left, r.bottom - r.top);
    SetWindowPos(g_wnd, HWND_TOP, r.left, r.top, r.right - r.left, r.bottom - r.top, SWP_FRAMECHANGED);
}
/* Full screen (F11, Alt+Enter, the round button, Options, or the title bar's maximize button) and back. Remembered. */
static void set_full(BOOL on) {
    static RECT was;
    if (on == g_full) return;
    LONG_PTR vis = GetWindowLongPtrW(g_wnd, GWL_STYLE) & WS_VISIBLE;
    g_full = on;
    g_hover = g_pressed = -1;
    if (on) {
        GetWindowRect(g_wnd, &was);
        SetWindowLongPtrW(g_wnd, GWL_STYLE, (LONG_PTR)(WS_POPUP | WS_SYSMENU | WS_MINIMIZEBOX | WS_CLIPCHILDREN) | vis);
        fill_screen();
    } else {
        fit_layout(0, 0);
        RECT r = {0, 0, S(CLIENT_W), S(CLIENT_H)};
        AdjustWindowRect(&r, WINDOW_STYLE, FALSE);
        SetWindowLongPtrW(g_wnd, GWL_STYLE, (LONG_PTR)WINDOW_STYLE | vis);
        SetWindowPos(g_wnd, NULL, was.left, was.top, r.right - r.left, r.bottom - r.top, SWP_FRAMECHANGED | SWP_NOZORDER);
    }
    hub_set("fullscreen", on ? L"1" : NULL);
    SendMessageW(ctl(ID_PFULL), BM_SETCHECK, on ? BST_CHECKED : BST_UNCHECKED, 0);
    redraw();
}
static const int GAME_IDS[] = {ID_TITLE, ID_BLURB, ID_G1, ID_G2, ID_G3, ID_GETSTATUS, ID_DOWNLOAD, ID_EXISTING, ID_DLPROG,
                               ID_ROMLBL, ID_ROM, ID_ROMBROWSE, ID_TOOLLBL, ID_TOOL, ID_TOOLBROWSE, ID_BUILD, ID_BUILDSTATUS,
                               ID_BUILDDETAIL, ID_BUILDPROG, ID_PLAY, ID_OPENDIR, ID_PLAYNOTE, ID_UNINSTALL};
static const int MODS_IDS[] = {ID_MTITLE, ID_MBLURB, ID_MLIST, ID_MADDFILE, ID_MADDDIR, ID_MREMOVE, ID_MOPEN, ID_MDOLPHIN,
                               ID_MDOLPHINNOTE, ID_MPLAY, ID_MSTATUS};
static const int OPTION_IDS[] = {ID_PTITLE, ID_PLOOKWII, ID_PLOOKCLASSIC, ID_PAUTO, ID_PMUSIC, ID_PMUSICDIR, ID_PARTDIR, ID_PNOTE, ID_PFULL};
static const int ONLINE_IDS[] = {ID_OTITLE, ID_OBLURB, ID_OG1, ID_HOST, ID_STOP, ID_COPY, ID_OSTATUS, ID_AUTOSTART,
                                 ID_OG2, ID_JOINLBL, ID_JOIN, ID_USEJOIN, ID_JOINNOTE, ID_UNSERVER};

static void create_controls(void) {
    const DWORD V = WS_VISIBLE;
    (void)V;
    /* The pages' controls sit on the white card that look.c paints (CARD_X..). */
    const int X = CARD_X + 14, W = CARD_W - 28;
    /* a game's page */
    add(L"STATIC", L"", 0, X, 16, W, 36, ID_TITLE, &g_font_big);
    add(L"STATIC", L"", 0, X, 54, W, 20, ID_BLURB, NULL);
    add(L"STATIC", L"", SS_PATHELLIPSIS, X + 16, 108, W - 32, 20, ID_GETSTATUS, NULL); /* a long folder gets "..." */
    add(L"BUTTON", L"Download && install", WS_TABSTOP, X + 16, 134, 190, 32, ID_DOWNLOAD, NULL);
    add(L"BUTTON", L"Use a folder I already have...", WS_TABSTOP, X + 216, 134, 230, 32, ID_EXISTING, NULL);
    add(L"BUTTON", L"Uninstall", WS_TABSTOP, X + 456, 134, W - 472, 32, ID_UNINSTALL, NULL);
    add(PROGRESS_CLASSW, L"", 0, X + 16, 174, W - 32, 10, ID_DLPROG, NULL);
    add(L"STATIC", L"Your disc image (.iso, .wbfs, .rvz...)", 0, X + 16, 230, W - 32, 18, ID_ROMLBL, NULL);
    add(L"EDIT", L"", WS_TABSTOP | WS_BORDER | ES_AUTOHSCROLL, X + 16, 250, W - 134, 26, ID_ROM, NULL);
    add(L"BUTTON", L"Browse...", WS_TABSTOP, X + W - 110, 249, 94, 28, ID_ROMBROWSE, NULL);
    add(L"STATIC", L"DolphinTool.exe (it comes with Dolphin; only used to unpack the disc)", 0, X + 16, 284, W - 32, 18, ID_TOOLLBL, NULL);
    add(L"EDIT", L"", WS_TABSTOP | WS_BORDER | ES_AUTOHSCROLL, X + 16, 304, W - 134, 26, ID_TOOL, NULL);
    add(L"BUTTON", L"Browse...", WS_TABSTOP, X + W - 110, 303, 94, 28, ID_TOOLBROWSE, NULL);
    add(L"BUTTON", L"Build", WS_TABSTOP, X + 16, 344, 190, 34, ID_BUILD, NULL);
    add(PROGRESS_CLASSW, L"", 0, X + 16, 388, 190, 10, ID_BUILDPROG, NULL);
    add(L"STATIC", L"", SS_EDITCONTROL, X + 220, 340, W - 236, 38, ID_BUILDSTATUS, NULL);
    add(L"STATIC", L"", SS_ENDELLIPSIS, X + 220, 382, W - 236, 20, ID_BUILDDETAIL, &g_font_small);
    add(L"BUTTON", L"Play", WS_TABSTOP | BS_DEFPUSHBUTTON, X + 16, 452, 190, 40, ID_PLAY, &g_font_big);
    add(L"BUTTON", L"Open folder", WS_TABSTOP, X + 216, 452, 120, 40, ID_OPENDIR, NULL);
    add(L"STATIC", L"Play opens the game's own launcher: graphics, controllers, Mii Maker and online rooms.", 0, X + 348, 450, W - 362, 48, ID_PLAYNOTE, &g_font_small);
    add(L"BUTTON", L"Mods...", WS_TABSTOP, SIDE_X + 26, 352, SIDE_W - 52, 34, ID_MODS, NULL); /* under the tile, left of the card */
    /* a game's mods */
    add(L"STATIC", L"", 0, X, 16, W, 36, ID_MTITLE, &g_font_big);
    add(L"STATIC", L"", 0, X, 54, W, 20, ID_MBLURB, NULL);
    {
        HWND lv = add(WC_LISTVIEWW, L"", WS_TABSTOP | WS_BORDER | LVS_REPORT | LVS_SINGLESEL | LVS_SHOWSELALWAYS, X + 16, 110, W - 32, 170, ID_MLIST, NULL);
        ListView_SetExtendedListViewStyle(lv, LVS_EX_CHECKBOXES | LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER);
        for (int k = 0; k < 3; k++) {
            LVCOLUMNW c = {LVCF_TEXT | LVCF_WIDTH};
            c.pszText = (wchar_t*)MOD_COLS[k].t;
            c.cx = S(MOD_COLS[k].w);
            ListView_InsertColumn(lv, k, &c);
        }
    }
    add(L"BUTTON", L"Add a mod (.zip or codes)...", WS_TABSTOP, X + 16, 288, 196, 30, ID_MADDFILE, NULL);
    add(L"BUTTON", L"Add a folder...", WS_TABSTOP, X + 220, 288, 116, 30, ID_MADDDIR, NULL);
    add(L"BUTTON", L"Remove", WS_TABSTOP, X + 344, 288, 80, 30, ID_MREMOVE, NULL);
    add(L"BUTTON", L"Open mods folder", WS_TABSTOP, X + 432, 288, W - 448, 30, ID_MOPEN, NULL);
    add(L"BUTTON", L"Play this game in Dolphin, with these mods and your save", WS_TABSTOP | BS_AUTOCHECKBOX, X + 16, 368, W - 32, 22, ID_MDOLPHIN, NULL);
    add(L"STATIC", L"", 0, X + 16, 394, W - 32, 52, ID_MDOLPHINNOTE, &g_font_small);
    add(L"BUTTON", L"Play", WS_TABSTOP | BS_DEFPUSHBUTTON, X + 16, 452, 190, 40, ID_MPLAY, &g_font_big);
    add(L"STATIC", L"", 0, X + 220, 452, W - 236, 44, ID_MSTATUS, &g_font_small);
    /* options */
    add(L"STATIC", L"Options", 0, X, 16, W, 36, ID_PTITLE, &g_font_big);
    add(L"BUTTON", L"Wii Menu: the games as channels, with the time and date below", WS_TABSTOP | BS_AUTORADIOBUTTON | WS_GROUP, X + 16, 112, W - 32, 24, ID_PLOOKWII, NULL);
    add(L"BUTTON", L"Classic: big tiles, three to a page", WS_TABSTOP | BS_AUTORADIOBUTTON, X + 16, 140, W - 32, 24, ID_PLOOKCLASSIC, NULL);
    add(L"BUTTON", L"Full screen (F11, or Alt+Enter)", WS_TABSTOP | BS_AUTOCHECKBOX | WS_GROUP, X + 16, 168, W - 32, 24, ID_PFULL, NULL);
    add(L"BUTTON", L"Keep games up to date: each newest release from GitHub, built from your disc", WS_TABSTOP | BS_AUTOCHECKBOX | WS_GROUP, X + 16, 250, W - 32, 24, ID_PAUTO, NULL);
    add(L"BUTTON", L"Menu music (songs from the Music folder)", WS_TABSTOP | BS_AUTOCHECKBOX, X + 16, 338, W - 32, 24, ID_PMUSIC, NULL);
    add(L"BUTTON", L"Open the Music folder", WS_TABSTOP, X + 16, 370, 190, 30, ID_PMUSICDIR, NULL);
    add(L"BUTTON", L"Open the Tile art folder", WS_TABSTOP, X + 16, 458, 190, 30, ID_PARTDIR, NULL);
    add(L"STATIC", L"Pictures there show on the games' tiles and channels.", 0, X + 216, 464, W - 232, 24, ID_PNOTE, &g_font_small);
    /* the online page */
    add(L"STATIC", L"Play online", 0, X, 16, W, 36, ID_OTITLE, &g_font_big);
    add(L"STATIC", L"Online play goes through a small relay server (one works for every game). One person runs it; "
                   L"everyone else only types its address.", 0, X, 54, W, 36, ID_OBLURB, NULL);
    add(L"BUTTON", L"Set up my server for me", WS_TABSTOP | BS_DEFPUSHBUTTON, X + 16, 122, 220, 36, ID_HOST, NULL);
    add(L"BUTTON", L"Stop server", WS_TABSTOP, X + 246, 122, 120, 36, ID_STOP, NULL);
    add(L"BUTTON", L"Copy address for friends", WS_TABSTOP, X + 376, 122, W - 392, 36, ID_COPY, NULL);
    add(L"EDIT", L"", WS_BORDER | WS_VSCROLL | ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL, X + 16, 168, W - 32, 156, ID_OSTATUS, NULL);
    add(L"BUTTON", L"Start my server automatically when I sign in to Windows", WS_TABSTOP | BS_AUTOCHECKBOX, X + 16, 332, W - 192, 22, ID_AUTOSTART, NULL);
    add(L"BUTTON", L"Uninstall server", WS_TABSTOP, X + W - 166, 328, 150, 30, ID_UNSERVER, NULL);
    add(L"STATIC", L"The server address your friend gave you", 0, X + 16, 398, W - 32, 18, ID_JOINLBL, NULL);
    add(L"EDIT", L"", WS_TABSTOP | WS_BORDER | ES_AUTOHSCROLL, X + 16, 418, W - 186, 28, ID_JOIN, NULL);
    add(L"BUTTON", L"Use this server", WS_TABSTOP, X + W - 160, 417, 144, 30, ID_USEJOIN, NULL);
    add(L"STATIC", L"Then open a game, go to Online, and join with the room code the host gives you.", 0, X + 16, 456, W - 32, 20, ID_JOINNOTE, &g_font_small);
}

static void refresh_nav(void) {
    for (int i = 0; i < NGAMES; i++) {
        int st = game_state(i);
        wchar_t ver[64] = L"", key_note[160];
        char key[64];
        hub_key(key, "version", i);
        hub_get(key, ver, 64);
        installed_version(i, ver, 64);
        if (update_available(i))
            _snwprintf(key_note, 160, L"Update %s available  \x00B7  %s", g_latest[i], ver);
        else if (build_outdated(i))
            _snwprintf(key_note, 160, L"Updated to %s: needs building", ver);
        else
            _snwprintf(key_note, 160, L"%s%s%s", st == BUILT ? L"Ready to play" : st == INSTALLED ? L"Installed: needs building" : L"Not installed",
                       ver[0] ? L"  \x00B7  " : L"", ver);
        wcscpy(g_note[i], key_note);
        g_note_hot[i] = update_available(i);
    }
    wcscpy(g_note[NGAMES], relay_running() ? L"Your server is running" : L"Host a server, or join a friend's");
    redraw();
}

static void refresh_page(void) {
    BOOL busy = g_busy != 0;
    for (size_t k = 0; k < sizeof GAME_IDS / sizeof *GAME_IDS; k++) ShowWindow(ctl(GAME_IDS[k]), g_page < NGAMES ? SW_SHOW : SW_HIDE);
    for (size_t k = 0; k < sizeof ONLINE_IDS / sizeof *ONLINE_IDS; k++) ShowWindow(ctl(ONLINE_IDS[k]), g_page == PAGE_ONLINE ? SW_SHOW : SW_HIDE);
    for (size_t k = 0; k < sizeof MODS_IDS / sizeof *MODS_IDS; k++) ShowWindow(ctl(MODS_IDS[k]), g_page == PAGE_MODS ? SW_SHOW : SW_HIDE);
    for (size_t k = 0; k < sizeof OPTION_IDS / sizeof *OPTION_IDS; k++) ShowWindow(ctl(OPTION_IDS[k]), g_page == PAGE_OPTIONS ? SW_SHOW : SW_HIDE);
    ShowWindow(ctl(ID_MODS), g_page < NGAMES && game_state(g_page) != NOT_INSTALLED ? SW_SHOW : SW_HIDE);
    if (g_page < NGAMES) {
        int on = 0;
        wchar_t md[MAX_PATH], pattern[MAX_PATH], label[64];
        mods_dir(g_page, md);
        path_join(pattern, md, L"*");
        WIN32_FIND_DATAW f;
        HANDLE h = FindFirstFileW(pattern, &f);
        if (h != INVALID_HANDLE_VALUE) {
            do {
                if (!(f.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || f.cFileName[0] == L'.') continue;
                wchar_t off[MAX_PATH], dir[MAX_PATH];
                path_join(dir, md, f.cFileName);
                path_join(off, dir, L"disabled");
                on += !file_exists(off);
            } while (FindNextFileW(h, &f));
            FindClose(h);
        }
        if (on) _snwprintf(label, 64, L"Mods (%d on)%s", on, dolphin_mode(g_page) ? L", Dolphin" : L"");
        else _snwprintf(label, 64, L"Mods...");
        SetWindowTextW(ctl(ID_MODS), label);
    }
    if (g_page == PAGE_MODS) {
        fill_mod_list();
        mods_page_text();
    }
    if (g_page == PAGE_OPTIONS) {
        SendMessageW(ctl(ID_PLOOKWII), BM_SETCHECK, look_wii() ? BST_CHECKED : BST_UNCHECKED, 0);
        SendMessageW(ctl(ID_PLOOKCLASSIC), BM_SETCHECK, look_wii() ? BST_UNCHECKED : BST_CHECKED, 0);
        SendMessageW(ctl(ID_PFULL), BM_SETCHECK, g_full ? BST_CHECKED : BST_UNCHECKED, 0);
        SendMessageW(ctl(ID_PAUTO), BM_SETCHECK, auto_update_on() ? BST_CHECKED : BST_UNCHECKED, 0);
        SendMessageW(ctl(ID_PMUSIC), BM_SETCHECK, music_on() ? BST_CHECKED : BST_UNCHECKED, 0);
    }
    if (g_page < NGAMES) {
        int i = g_page, st = game_state(i);
        BOOL mine = g_job_game == i; /* this page's game is the one working */
        SetWindowTextW(ctl(ID_TITLE), GAMES[i].title);
        SetWindowTextW(ctl(ID_BLURB), GAMES[i].blurb);
        if (g_msg[i][0][0]) {
            SetWindowTextW(ctl(ID_GETSTATUS), g_msg[i][0]);
        } else {
            wchar_t d[MAX_PATH], ver[64] = L"";
            char key[64];
            game_dir(i, d);
            (void)key;
            installed_version(i, ver, 64);
            wchar_t* t = st == NOT_INSTALLED ? wdup_printf(L"%s isn't installed yet. About 160 MB from GitHub.", GAMES[i].repo)
                         : update_available(i) ? wdup_printf(L"Installed %s. Version %s is out: press Update.", ver, g_latest[i])
                                               : wdup_printf(L"Installed%s%s in %s", ver[0] ? L" " : L"", ver, d);
            SetWindowTextW(ctl(ID_GETSTATUS), t);
            free(t);
        }
        if (st != NOT_INSTALLED && update_available(i)) {
            wchar_t label[80];
            _snwprintf(label, 80, L"Update to %s", g_latest[i]);
            SetWindowTextW(ctl(ID_DOWNLOAD), label);
        } else {
            SetWindowTextW(ctl(ID_DOWNLOAD), st == NOT_INSTALLED ? L"Download && install" : L"Update to newest");
        }
        EnableWindow(ctl(ID_DOWNLOAD), !busy);
        EnableWindow(ctl(ID_EXISTING), !busy);
        EnableWindow(ctl(ID_UNINSTALL), !busy && st != NOT_INSTALLED);
        EnableWindow(ctl(ID_BUILD), !busy && st != NOT_INSTALLED);
        EnableWindow(ctl(ID_ROMBROWSE), !busy);
        EnableWindow(ctl(ID_TOOLBROWSE), !busy);
        EnableWindow(ctl(ID_PLAY), st == BUILT && !(busy && mine));
        EnableWindow(ctl(ID_OPENDIR), st != NOT_INSTALLED);
        SetWindowTextW(ctl(ID_BUILD), build_outdated(i) ? L"Build the update" : st == BUILT ? L"Build again" : L"Build");
        if (!(busy && mine)) {
            wchar_t rom[MAX_PATH] = L"", tool[MAX_PATH] = L"";
            char key[64];
            hub_key(key, "rom", i);
            hub_get(key, rom, MAX_PATH);
            SetWindowTextW(ctl(ID_ROM), rom);
            find_dolphin_tool(tool);
            SetWindowTextW(ctl(ID_TOOL), tool);
            SetWindowTextW(ctl(ID_BUILDSTATUS), g_msg[i][1][0] ? g_msg[i][1]
                                                : build_outdated(i) ? L"Updated: press Build again so the new version is the one that plays."
                                                : st == BUILT ? L"Built and ready." : st == INSTALLED ? L"Pick your disc image and press Build." : L"Install the game files first (step 1).");
            SetWindowTextW(ctl(ID_BUILDDETAIL), L"");
        }
        ShowWindow(ctl(ID_DLPROG), busy && mine && g_prog_id == ID_DLPROG ? SW_SHOW : SW_HIDE);
        ShowWindow(ctl(ID_BUILDPROG), busy && mine && g_prog_id == ID_BUILDPROG ? SW_SHOW : SW_HIDE);
    } else if (g_page == PAGE_ONLINE) {
        BOOL running = relay_running();
        EnableWindow(ctl(ID_HOST), !busy);
        EnableWindow(ctl(ID_STOP), !busy && running);
        EnableWindow(ctl(ID_UNSERVER), !busy);
        EnableWindow(ctl(ID_COPY), g_friend_addr[0] != 0);
        SetWindowTextW(ctl(ID_HOST), running ? L"Set up my server again" : L"Set up my server for me");
        SendMessageW(ctl(ID_AUTOSTART), BM_SETCHECK, autostart_on() ? BST_CHECKED : BST_UNCHECKED, 0);
        if (!busy && GetWindowTextLengthW(ctl(ID_OSTATUS)) == 0)
            SetWindowTextW(ctl(ID_OSTATUS), running ? L"Your server is running. Press \"Set up my server again\" to see its addresses."
                                                    : L"Press \"Set up my server for me\". It starts the server, lets it through Windows Firewall, "
                                                      L"asks your router to open the port, and points your games at it.");
        wchar_t join[128];
        hub_get("relay_join", join, 128);
        if (GetWindowTextLengthW(ctl(ID_JOIN)) == 0) SetWindowTextW(ctl(ID_JOIN), join);
        SetWindowTextW(ctl(ID_COPY), L"Copy address for friends");
    }
    redraw();
}

static BOOL pick_file(const wchar_t* filter, wchar_t* out) {
    OPENFILENAMEW of = {sizeof of};
    wchar_t buf[MAX_PATH];
    wcscpy(buf, out);
    of.hwndOwner = g_wnd;
    of.lpstrFilter = filter;
    of.lpstrFile = buf;
    of.nMaxFile = MAX_PATH;
    of.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    if (!GetOpenFileNameW(&of)) return FALSE;
    wcscpy(out, buf);
    return TRUE;
}
static BOOL pick_folder(wchar_t* out) {
    IFileOpenDialog* d = NULL;
    BOOL ok = FALSE;
    if (FAILED(CoCreateInstance(&CLSID_FileOpenDialog, NULL, CLSCTX_INPROC_SERVER, &IID_IFileOpenDialog, (void**)&d))) return FALSE;
    DWORD opts;
    IFileOpenDialog_GetOptions(d, &opts);
    IFileOpenDialog_SetOptions(d, opts | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM);
    IFileOpenDialog_SetTitle(d, L"The folder with that recomp's Launcher.exe");
    if (SUCCEEDED(IFileOpenDialog_Show(d, g_wnd))) {
        IShellItem* item;
        if (SUCCEEDED(IFileOpenDialog_GetResult(d, &item))) {
            wchar_t* p;
            if (SUCCEEDED(IShellItem_GetDisplayName(item, SIGDN_FILESYSPATH, &p))) {
                wcsncpy(out, p, MAX_PATH - 1);
                out[MAX_PATH - 1] = 0;
                CoTaskMemFree(p);
                ok = TRUE;
            }
            IShellItem_Release(item);
        }
    }
    IFileOpenDialog_Release(d);
    return ok;
}

static void start_job(LPTHREAD_START_ROUTINE fn, void* arg, int game, int prog_id) {
    if (InterlockedCompareExchange(&g_busy, 1, 0)) return;
    g_job_game = game;
    g_prog_id = prog_id;
    if (game >= 0) g_msg[game][0][0] = g_msg[game][1][0] = 0;
    refresh_page();
    HANDLE t = CreateThread(NULL, 0, fn, arg, 0, NULL);
    if (t) CloseHandle(t); else { g_busy = 0; g_job_game = -1; refresh_page(); }
}

static void enqueue(int game, int build, BOOL first) {
    int item = game * 2 + (build ? 1 : 0);
    for (int k = 0; k < g_queue_len; k++)
        if (g_queue[k] == item) return;
    if (g_queue_len == (int)(sizeof g_queue / sizeof *g_queue)) return;
    if (first) {
        memmove(g_queue + 1, g_queue, g_queue_len * sizeof *g_queue);
        g_queue[0] = item;
    } else {
        g_queue[g_queue_len] = item;
    }
    g_queue_len++;
}

/* What a game is built again from after an update: the disc it was unpacked from (its game folder), else the disc
   image picked before. FALSE when there's neither. */
static BOOL build_source(int i, BuildArgs* a) {
    wchar_t d[MAX_PATH], p[MAX_PATH];
    char key[64];
    game_dir(i, d);
    a->game = i;
    a->tool[0] = 0;
    _snwprintf(p, MAX_PATH, L"%s\\game\\DATA\\sys\\main.dol", d);
    wchar_t q[MAX_PATH];
    _snwprintf(q, MAX_PATH, L"%s\\game\\sys\\main.dol", d);
    if (file_exists(p) || file_exists(q)) {
        path_join(a->rom, d, L"game");
        return TRUE;
    }
    hub_key(key, "rom", i);
    hub_get(key, a->rom, MAX_PATH);
    if (!a->rom[0] || !file_exists(a->rom)) return FALSE;
    find_dolphin_tool(a->tool);
    return file_exists(a->tool);
}

static void start_build(BuildArgs* a) {
    char key[64];
    if (a->tool[0]) hub_set("dolphin_tool", a->tool);
    if (!dir_exists(a->rom)) {
        hub_key(key, "rom", a->game);
        hub_set(key, a->rom);
    }
    g_build_started = GetTickCount();
    SetTimer(g_wnd, TIMER_BUILD, 1000, NULL);
    g_job_kind = JOB_BUILD;
    start_job(build_job, a, a->game, ID_BUILDPROG);
}

/* Starts the next waiting job, if nothing is running. A game that's open waits: its files are in use. */
static void run_queue(void) {
    while (!g_busy && g_queue_len) {
        int item = g_queue[0], i = item / 2, build = item % 2;
        wchar_t d[MAX_PATH];
        game_dir(i, d);
        if (running_from(d)) {
            _snwprintf(g_msg[i][build], 600, build ? L"The update is installed. Close %s to let it build."
                                                   : L"Version %s is ready to install. Close %s to let it update.",
                       build ? GAMES[i].title : g_latest[i], GAMES[i].title);
            SetTimer(g_wnd, TIMER_UPDATES, UPDATE_RETRY_MS, NULL);
            refresh_page();
            return;
        }
        g_queue_len--;
        memmove(g_queue, g_queue + 1, g_queue_len * sizeof *g_queue);
        if (!build) {
            if (!update_available(i)) continue;
            g_job_kind = JOB_DOWNLOAD;
            start_job(download_job, (void*)(INT_PTR)i, i, ID_DLPROG);
        } else {
            BuildArgs* a = calloc(1, sizeof *a);
            if (!build_outdated(i) || !build_source(i, a)) {
                free(a);
                continue;
            }
            start_build(a);
        }
    }
}

/* While building: elapsed time and the newest line of the game's build-log.txt. */
static void show_build_detail(void) {
    if (g_job_game < 0 || g_page != g_job_game) return;
    wchar_t log[MAX_PATH], line[200] = L"";
    game_file(g_job_game, L"build-log.txt", log);
    HANDLE f = CreateFileW(log, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (f != INVALID_HANDLE_VALUE) {
        LARGE_INTEGER size;
        GetFileSizeEx(f, &size);
        char buf[4097];
        LONGLONG from = size.QuadPart > 4096 ? size.QuadPart - 4096 : 0;
        LARGE_INTEGER at = {.QuadPart = from};
        SetFilePointerEx(f, at, NULL, FILE_BEGIN);
        DWORD got = 0;
        ReadFile(f, buf, 4096, &got, NULL);
        buf[got] = 0;
        CloseHandle(f);
        int end = (int)got;
        while (end > 0 && (buf[end - 1] == '\n' || buf[end - 1] == '\r' || buf[end - 1] == ' ')) end--;
        int start = end;
        while (start > 0 && buf[start - 1] != '\n') start--;
        if (end > start) {
            wchar_t* w = from_utf8(buf + start, end - start);
            wcsncpy(line, w, 199);
            line[199] = 0;
            free(w);
        }
    }
    DWORD s = (GetTickCount() - g_build_started) / 1000;
    wchar_t text[260];
    if (!wcsncmp(line, L"gcc ", 4) || wcsstr(line, L"gcc.exe ")) wcscpy(line, L"Compiling the game's code...");
    _snwprintf(text, 260, L"%lu:%02lu elapsed   %s", s / 60, s % 60, line);
    SetWindowTextW(ctl(ID_BUILDDETAIL), text);
}

static void on_command(int id) {
    if (id >= ID_NAV && id <= ID_NAV + NGAMES) {
        go_page(id - ID_NAV);
        return;
    }
    if (id == IDCANCEL) { /* Esc: back (from a game's mods to the game, otherwise home) */
        if (g_page != PAGE_HOME) go_back();
        return;
    }
    switch (id) { /* the Mods and Options pages */
    case ID_MODS:
        if (g_page < NGAMES) {
            open_mods(g_page);
            go_page(PAGE_MODS);
        }
        return;
    case ID_MADDFILE: add_mod_file(); return;
    case ID_MADDDIR: add_mod_folder(); return;
    case ID_MREMOVE: remove_selected_mod(); return;
    case ID_MOPEN: {
        wchar_t md[MAX_PATH];
        mods_dir(g_mods_game, md);
        CreateDirectoryW(md, NULL);
        ShellExecuteW(g_wnd, NULL, md, NULL, NULL, SW_SHOWNORMAL);
        return;
    }
    case ID_MDOLPHIN: {
        char key[64];
        hub_key(key, "dolphin", g_mods_game);
        hub_set(key, SendMessageW(ctl(ID_MDOLPHIN), BM_GETCHECK, 0, 0) == BST_CHECKED ? L"1" : NULL);
        mods_page_text();
        return;
    }
    case ID_MPLAY:
        play_game(g_mods_game);
        return;
    case ID_PLOOKWII:
    case ID_PLOOKCLASSIC:
        hub_set("look", id == ID_PLOOKWII ? NULL : L"classic");
        return;
    case ID_PFULL:
        set_full(!g_full);
        break;
    case ID_PAUTO: {
        BOOL on = SendMessageW(ctl(ID_PAUTO), BM_GETCHECK, 0, 0) == BST_CHECKED;
        hub_set("auto_update", on ? L"1" : L"0");
        if (on) check_updates();
        return;
    }
    case ID_PMUSIC:
        if (SendMessageW(ctl(ID_PMUSIC), BM_GETCHECK, 0, 0) == BST_CHECKED) { hub_set("music", L"1"); music_resume(); }
        else { hub_set("music", L"0"); music_pause(); }
        return;
    case ID_PMUSICDIR: {
        wchar_t d[MAX_PATH];
        ensure_music_folder();
        music_dir(d);
        ShellExecuteW(g_wnd, NULL, d, NULL, NULL, SW_SHOWNORMAL);
        return;
    }
    case ID_PARTDIR: {
        wchar_t d[MAX_PATH];
        ensure_art_folder();
        art_dir(d);
        ShellExecuteW(g_wnd, NULL, d, NULL, NULL, SW_SHOWNORMAL);
        return;
    }
    default:
        break;
    }
    int i = g_page;
    char key[64];
    wchar_t buf[MAX_PATH];
    switch (id) {
    case ID_DOWNLOAD:
        g_job_kind = JOB_DOWNLOAD;
        start_job(download_job, (void*)(INT_PTR)i, i, ID_DLPROG);
        break;
    case ID_EXISTING:
        if (pick_folder(buf)) {
            wchar_t l[MAX_PATH];
            path_join(l, buf, L"Launcher.exe");
            if (!file_exists(l)) {
                MessageBoxW(g_wnd, L"There's no Launcher.exe in that folder. Pick the folder you unpacked the recomp into.", L"Recomp Hub", MB_ICONWARNING);
                break;
            }
            hub_key(key, "dir", i);
            hub_set(key, buf);
            wchar_t rel[MAX_PATH];
            path_join(rel, buf, L"release.txt");
            char* v = read_file(rel, NULL);
            if (v) {
                char* nl = strpbrk(v, "\r\n");
                if (nl) *nl = 0;
                wchar_t* w = from_utf8(v, -1);
                hub_key(key, "version", i);
                hub_set(key, w);
                free(w);
                free(v);
            }
            refresh_nav();
            refresh_page();
        }
        break;
    case ID_ROMBROWSE:
        GetWindowTextW(ctl(ID_ROM), buf, MAX_PATH);
        if (pick_file(L"Wii disc images\0*.iso;*.wbfs;*.rvz;*.wia;*.gcz;*.ciso\0All files\0*.*\0", buf)) {
            SetWindowTextW(ctl(ID_ROM), buf);
            hub_key(key, "rom", i);
            hub_set(key, buf);
        }
        break;
    case ID_TOOLBROWSE:
        GetWindowTextW(ctl(ID_TOOL), buf, MAX_PATH);
        if (pick_file(L"DolphinTool\0DolphinTool.exe\0Programs\0*.exe\0", buf)) {
            SetWindowTextW(ctl(ID_TOOL), buf);
            hub_set("dolphin_tool", buf);
        }
        break;
    case ID_BUILD: {
        if (game_state(i) == NOT_INSTALLED) break; /* the button is off then, but a message can still reach it */
        BuildArgs* a = calloc(1, sizeof *a);
        a->game = i;
        GetWindowTextW(ctl(ID_ROM), a->rom, MAX_PATH);
        GetWindowTextW(ctl(ID_TOOL), a->tool, MAX_PATH);
        if (!a->rom[0] || (!file_exists(a->rom) && !dir_exists(a->rom))) {
            MessageBoxW(g_wnd, L"Pick your disc image first.", L"Recomp Hub", MB_ICONINFORMATION);
            free(a);
            break;
        }
        if (!dir_exists(a->rom) && !file_exists(a->tool)) {
            MessageBoxW(g_wnd, L"Recomp Hub needs DolphinTool.exe to unpack the disc. It's in your Dolphin folder: install Dolphin "
                               L"from dolphin-emu.org if you don't have it, then press Browse next to DolphinTool.", L"Recomp Hub", MB_ICONINFORMATION);
            free(a);
            break;
        }
        start_build(a);
        break;
    }
    case ID_PLAY:
    case ID_OPENDIR: {
        wchar_t d[MAX_PATH], exe[MAX_PATH];
        game_dir(i, d);
        path_join(exe, d, L"Launcher.exe");
        if (id == ID_PLAY) {
            play_game(i);
            break;
        }
        ShellExecuteW(g_wnd, L"open", d, NULL, d, SW_SHOWNORMAL);
        (void)exe;
        break;
    }
    case ID_UNINSTALL: {
        if (game_state(i) == NOT_INSTALLED) break;
        wchar_t d[MAX_PATH];
        game_dir(i, d);
        if (running_from(d)) {
            wchar_t* m = wdup_printf(L"%s or its launcher is still open. Close it first, then press Uninstall again.", GAMES[i].title);
            MessageBoxW(g_wnd, m, L"Recomp Hub", MB_ICONINFORMATION);
            free(m);
            break;
        }
        if (hub_made_folder(i)) {
            wchar_t* m = wdup_printf(L"Uninstall %s?\n\nThis deletes %s: the game files, the built game, and its save data "
                                     L"(your Miis and records). To keep those, first export them with Save data in the "
                                     L"game's launcher (press Play).\n\nYour disc image isn't touched.", GAMES[i].title, d);
            int yes = MessageBoxW(g_wnd, m, L"Uninstall", MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) == IDYES;
            free(m);
            if (yes) start_job(uninstall_job, (void*)(INT_PTR)i, i, ID_DLPROG);
        } else {
            /* A folder the player chose with "Use a folder I already have": it may hold their own work, so the hub
               only lets go of it and deletes nothing. */
            wchar_t* m = wdup_printf(L"Recomp Hub didn't install %s; you chose this folder:\n\n%s\n\nRemove it from Recomp Hub? "
                                     L"Nothing is deleted: the folder stays where it is.", GAMES[i].title, d);
            int yes = MessageBoxW(g_wnd, m, L"Uninstall", MB_YESNO | MB_ICONQUESTION) == IDYES;
            free(m);
            if (yes) {
                hub_key(key, "dir", i);
                hub_set(key, NULL);
                hub_key(key, "version", i);
                hub_set(key, NULL);
                _snwprintf(g_msg[i][0], 600, L"Recomp Hub no longer uses %s (nothing was deleted).", d);
                g_msg[i][1][0] = 0;
                refresh_nav();
                refresh_page();
            }
        }
        break;
    }
    case ID_UNSERVER:
        if (MessageBoxW(g_wnd, L"Uninstall your server from this PC?\n\nThis stops it, turns off starting at sign-in, closes the "
                               L"router port if Recomp Hub opened it, removes the Windows Firewall rule (Windows will ask), "
                               L"and deletes the Server folder. Joining a friend's server still works.",
                        L"Uninstall server", MB_YESNO | MB_ICONQUESTION) != IDYES)
            break;
        SetWindowTextW(ctl(ID_OSTATUS), L"");
        start_job(remove_server_job, NULL, -1, 0);
        break;
    case ID_HOST:
        SetWindowTextW(ctl(ID_OSTATUS), L"");
        start_job(host_job, NULL, -1, 0);
        break;
    case ID_STOP:
        count_processes(L"wsr_relay.exe", TRUE);
        Sleep(200);
        SetWindowTextW(ctl(ID_OSTATUS), L"Server stopped.");
        refresh_nav();
        refresh_page();
        break;
    case ID_COPY:
        if (g_friend_addr[0] && OpenClipboard(g_wnd)) {
            EmptyClipboard();
            size_t n = (wcslen(g_friend_addr) + 1) * sizeof(wchar_t);
            HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE, n);
            memcpy(GlobalLock(h), g_friend_addr, n);
            GlobalUnlock(h);
            SetClipboardData(CF_UNICODETEXT, h);
            CloseClipboard();
            SetWindowTextW(ctl(ID_COPY), L"Copied!");
        }
        break;
    case ID_AUTOSTART:
        set_autostart(SendMessageW(ctl(ID_AUTOSTART), BM_GETCHECK, 0, 0) == BST_CHECKED);
        break;
    case ID_USEJOIN: {
        wchar_t addr[128];
        GetWindowTextW(ctl(ID_JOIN), addr, 128);
        wchar_t* p = addr;
        while (*p == L' ') p++;
        for (size_t n = wcslen(p); n && p[n - 1] == L' '; n--) p[n - 1] = 0;
        if (!*p) { MessageBoxW(g_wnd, L"Type the address your friend gave you.", L"Recomp Hub", MB_ICONINFORMATION); break; }
        hub_set("relay_join", p);
        int n = point_games_at(p);
        wchar_t* msg = n ? wdup_printf(L"Done: %d installed game(s) now use %s.\n\nOpen a game, go to Online, and join with the host's room code.", n, p)
                         : wdup_printf(L"Saved %s. Install a game and press Use this server again.", p);
        MessageBoxW(g_wnd, msg, L"Recomp Hub", MB_ICONINFORMATION);
        free(msg);
        break;
    }
    }
}

static LRESULT CALLBACK wnd_proc(HWND w, UINT m, WPARAM wp, LPARAM lp) {
    switch (m) {
    case WM_CREATE:
        g_wnd = w;
        create_controls();
        ensure_music_folder();
        ensure_art_folder();
        load_tile_pictures();
        fetch_covers(); /* box art for games without a picture, in the background */
        { /* the page of tiles last shown */
            wchar_t v[8];
            hub_get("home_page", v, 8);
            g_home_page = v[0] >= L'0' && v[0] - L'0' < HOME_PAGES ? v[0] - L'0' : 0;
        }
        start_intro(.55, .09); /* the tiles drop in */
        layout_hits();
        if (music_on()) music_next();
        refresh_nav();
        refresh_page();
        check_updates();
        SetTimer(w, TIMER_UPDATES, UPDATE_EVERY_MS, NULL);
        SetTimer(w, TIMER_CLOCK, 10000, NULL); /* the Wii look's clock */
        return 0;
    case WM_NOTIFY: { /* a mod's tick box */
        NMHDR* n = (NMHDR*)lp;
        if (n->code == NM_CUSTOMDRAW && n->idFrom != ID_MLIST) return paint_check((NMCUSTOMDRAW*)lp);
        if (n->idFrom == ID_MLIST && n->code == LVN_ITEMCHANGED && !g_filling_mods) {
            NMLISTVIEW* v = (NMLISTVIEW*)lp;
            if ((v->uChanged & LVIF_STATE) && ((v->uNewState ^ v->uOldState) & LVIS_STATEIMAGEMASK) && v->iItem >= 0)
                set_mod_on(v->iItem, ListView_GetCheckState(n->hwndFrom, v->iItem));
        }
        return 0;
    }
    case WM_DOLPHIN_DONE: {
        wchar_t* text = (wchar_t*)lp;
        SetWindowTextW(ctl(ID_MSTATUS), text);
        free(text);
        refresh_nav();
        return 0;
    }
    case WM_COMMAND:
        if (HIWORD(wp) == BN_CLICKED) on_command(LOWORD(wp));
        return 0;
    case WM_CTLCOLORSTATIC: {
        HDC dc = (HDC)wp;
        SetBkColor(dc, RGB(255, 255, 255));
        int id = GetDlgCtrlID((HWND)lp);
        SetTextColor(dc, id == ID_SUBHEAD || id == ID_UPDATENOTE || id == ID_BUILDDETAIL || id == ID_PLAYNOTE || id == ID_JOINNOTE ? RGB(96, 96, 96) : RGB(20, 20, 20));
        return (LRESULT)g_white;
    }
    case WM_ERASEBKGND:
        return 1; /* WM_PAINT covers everything */
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(w, &ps);
        paint_window(dc);
        EndPaint(w, &ps);
        return 0;
    }
    case WM_MOUSEMOVE:
        on_mouse_move((short)LOWORD(lp), (short)HIWORD(lp));
        return 0;
    case WM_MOUSELEAVE:
        on_mouse_leave();
        return 0;
    case WM_LBUTTONDOWN:
        g_pressed = hit_at((short)LOWORD(lp), (short)HIWORD(lp));
        redraw(); /* a pressed tile sinks a little */
        if (g_page == PAGE_HOME) SetFocus(w);
        return 0;
    case WM_LBUTTONUP: {
        int h = hit_at((short)LOWORD(lp), (short)HIWORD(lp));
        int was = g_pressed;
        g_pressed = -1;
        if (h >= 0 && h == was) activate(h);
        redraw();
        return 0;
    }
    case WM_MOUSEWHEEL: /* the wheel turns the home screen's pages */
        if (g_page == PAGE_HOME && g_launch < 0 && !look_wii()) show_home_page(g_home_page + (GET_WHEEL_DELTA_WPARAM(wp) < 0 ? 1 : -1), TRUE);
        return 0;
    case WM_XBUTTONUP: /* the mouse's back button */
        if (HIWORD(wp) == XBUTTON1 && g_page != PAGE_HOME) go_back();
        return TRUE;
    case WM_SETCURSOR:
        if ((HWND)wp == w && LOWORD(lp) == HTCLIENT && g_hover >= 0) {
            SetCursor(LoadCursor(NULL, IDC_HAND));
            return TRUE;
        }
        break;
    case MM_MCINOTIFY: /* a song ended: the next one (or the same again) */
        if (wp == MCI_NOTIFY_SUCCESSFUL && music_on() && !g_music_paused) music_next();
        return 0;
    case WM_ACTIVATEAPP:
        g_app_active = (BOOL)wp;
        if (wp && load_tile_pictures()) redraw(); /* pictures added to Tile art meanwhile */
        anim_kick();
        if (wp && g_music_away) {
            g_music_away = FALSE;
            music_resume();
        }
        return 0;
    case WM_SIZE:
        if (wp == SIZE_MAXIMIZED && !g_full) { /* by a window shortcut: that means full screen here */
            PostMessageW(w, WM_SYSCOMMAND, SC_RESTORE, 0);
            PostMessageW(w, WM_SYSCOMMAND, SC_MAXIMIZE, 0);
            return 0;
        }
        if (wp == SIZE_MINIMIZED) music_pause();
        else if (wp == SIZE_RESTORED && !g_music_away) music_resume();
        return 0;
    case WM_SYSCOMMAND:
        if ((wp & 0xFFF0) == SC_MAXIMIZE) { /* the title bar's button, or a double click on it */
            set_full(TRUE);
            return 0;
        }
        break;
    case WM_DISPLAYCHANGE: /* the screen changed size under it */
        if (g_full) {
            fill_screen();
            redraw();
        }
        return 0;
    case WM_JOB_STATUS: {
        wchar_t* text = (wchar_t*)lp;
        if (wp == 2) {
            SetWindowTextW(ctl(ID_OSTATUS), text);
            SendMessageW(ctl(ID_OSTATUS), EM_SETSEL, 0, 0); /* show the top: the addresses */
            SendMessageW(ctl(ID_OSTATUS), EM_SCROLLCARET, 0, 0);
        } else if (g_job_game >= 0) {
            wcsncpy(g_msg[g_job_game][wp], text, 599);
            g_msg[g_job_game][wp][599] = 0;
            if (g_page == g_job_game) SetWindowTextW(ctl(wp == 0 ? ID_GETSTATUS : ID_BUILDSTATUS), text);
        }
        free(text);
        return 0;
    }
    case WM_JOB_PROGRESS: {
        HWND bar = g_prog_id ? ctl(g_prog_id) : NULL;
        if (!bar) return 0;
        int pct = (int)wp;
        LONG_PTR st = GetWindowLongPtrW(bar, GWL_STYLE);
        if (pct < 0) {
            if (!(st & PBS_MARQUEE)) SetWindowLongPtrW(bar, GWL_STYLE, st | PBS_MARQUEE);
            SendMessageW(bar, PBM_SETMARQUEE, TRUE, 30);
        } else {
            SendMessageW(bar, PBM_SETMARQUEE, FALSE, 0);
            if (st & PBS_MARQUEE) SetWindowLongPtrW(bar, GWL_STYLE, st & ~PBS_MARQUEE);
            SendMessageW(bar, PBM_SETPOS, pct, 0);
        }
        return 0;
    }
    case WM_TIMER:
        if (wp == TIMER_ANIM) {
            anim_frame();
            return 0;
        }
        if (wp == TIMER_BUILD) show_build_detail();
        if (wp == TIMER_CLOCK && g_page == PAGE_HOME && look_wii()) {
            static int shown = -1;
            SYSTEMTIME now;
            GetLocalTime(&now);
            if (now.wMinute != shown) { shown = now.wMinute; redraw(); }
        }
        if (wp == TIMER_UPDATES) {
            SetTimer(w, TIMER_UPDATES, UPDATE_EVERY_MS, NULL); /* back to the usual pace after a retry */
            check_updates();
        }
        return 0;
    case WM_COVERS_FETCHED:
        if (load_tile_pictures()) redraw();
        return 0;
    case WM_UPDATES_CHECKED: {
        wchar_t(*found)[64] = (wchar_t(*)[64])lp;
        for (int i = 0; i < NGAMES; i++) {
            if (found[i][0]) wcscpy(g_latest[i], found[i]);
            /* Only games the hub installed update by themselves; a folder the player chose may be their own work. */
            if (auto_update_on() && hub_made_folder(i) && update_available(i)) enqueue(i, 0, FALSE);
            else if (auto_update_on() && hub_made_folder(i) && build_outdated(i)) enqueue(i, 1, FALSE);
        }
        free(found);
        refresh_nav();
        if (!g_busy) refresh_page();
        run_queue();
        return 0;
    }
    case WM_JOB_DONE: {
        int game = g_job_game, kind = g_job_kind;
        KillTimer(w, TIMER_BUILD);
        g_busy = 0;
        g_job_game = -1;
        g_job_kind = JOB_OTHER;
        /* An update of a game that was built: build it again from its disc, so the new version is what plays. */
        if (kind == JOB_DOWNLOAD && game >= 0 && build_outdated(game)) {
            BuildArgs a;
            if (build_source(game, &a)) {
                enqueue(game, 1, TRUE);
                _snwprintf(g_msg[game][1], 600, L"Building the update from your disc. This takes a while; you can leave it running.");
            } else {
                _snwprintf(g_msg[game][1], 600, L"Updated. Pick your disc image and press \"Build the update\" so the new version plays.");
            }
        }
        refresh_nav();
        refresh_page();
        run_queue();
        return 0;
    }
    case WM_CLOSE:
        if (g_busy && MessageBoxW(w, L"Recomp Hub is still working. Close it anyway? (A build in progress keeps running until it finishes.)",
                                  L"Recomp Hub", MB_YESNO | MB_ICONQUESTION) != IDYES)
            return 0;
        music_close();
        DestroyWindow(w);
        return 0;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(w, m, wp, lp);
}

/* F11 and Alt+Enter turn full screen on and off, once per press. Esc leaves it from the home screen; on the pages
   Esc is Back, as ever. */
static BOOL full_key(const MSG* m) {
    if ((m->message == WM_KEYDOWN && m->wParam == VK_F11) || (m->message == WM_SYSKEYDOWN && m->wParam == VK_RETURN)) {
        if (!(m->lParam & (1 << 30))) set_full(!g_full);
        return TRUE;
    }
    if (m->message != WM_KEYDOWN || m->wParam != VK_ESCAPE || !g_full || g_page != PAGE_HOME) return FALSE;
    set_full(FALSE);
    return TRUE;
}

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE prev, PWSTR cmd, int show) {
    (void)prev;
    g_inst = inst;
    GetModuleFileNameW(NULL, g_exe, MAX_PATH);
    wcscpy(g_dir, g_exe);
    *wcsrchr(g_dir, L'\\') = 0;
    path_join(g_ini, g_dir, L"RecompHub.ini");
    if (cmd && wcsstr(cmd, L"--server")) return start_relay() ? 0 : 1;
    if (cmd && wcsstr(cmd, L"--test-dolphin-setup")) { /* <repo>: sets Dolphin up for that game, writes the command, starts nothing */
        const wchar_t* repo = wcsstr(cmd, L"--test-dolphin-setup") + 21;
        for (int i = 0; i < NGAMES; i++)
            if (!_wcsnicmp(repo, GAMES[i].repo, wcslen(GAMES[i].repo))) {
                g_dolphin_dry_run = TRUE;
                wchar_t* why = play_with_dolphin(i);
                if (why) { MessageBoxW(NULL, why, L"Recomp Hub", MB_OK); free(why); return 1; }
                return 0;
            }
        return 2;
    }

    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    INITCOMMONCONTROLSEX icc = {sizeof icc, ICC_STANDARD_CLASSES | ICC_PROGRESS_CLASS | ICC_LISTVIEW_CLASSES};
    InitCommonControlsEx(&icc);
    HDC screen = GetDC(NULL);
    g_dpi = g_base_dpi = GetDeviceCaps(screen, LOGPIXELSY);
    ReleaseDC(NULL, screen);
    make_fonts();
    g_white = CreateSolidBrush(RGB(255, 255, 255));

    WNDCLASSW wc = {0};
    wc.lpfnWndProc = wnd_proc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.hbrBackground = g_white;
    wc.hIcon = LoadIconW(inst, MAKEINTRESOURCEW(1));
    wc.lpszClassName = L"RecompHub";
    RegisterClassW(&wc);
    DWORD style = WINDOW_STYLE;
    RECT r = {0, 0, S(CLIENT_W), S(CLIENT_H)};
    AdjustWindowRect(&r, style, FALSE);
    HWND w = CreateWindowW(L"RecompHub", L"Recomp Hub " HUB_VERSION, style, CW_USEDEFAULT, CW_USEDEFAULT,
                           r.right - r.left, r.bottom - r.top, NULL, NULL, inst, NULL);
    {
        wchar_t v[8] = L"";
        hub_get("fullscreen", v, 8);
        if (!wcscmp(v, L"1")) set_full(TRUE); /* as it was left */
    }
    ShowWindow(w, show);
    MSG msg;
    while (GetMessageW(&msg, NULL, 0, 0)) {
        if (full_key(&msg)) continue;
        if (msg.message == WM_KEYDOWN && home_key(msg.wParam)) continue;
        if (IsDialogMessageW(w, &msg)) continue;
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    CoUninitialize();
    return 0;
}
