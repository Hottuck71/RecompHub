/* Mods, for every game, from the hub: each mod is a folder in <game folder>\mods (a file named "disabled" in it
   switches it off). The kinds people make for Dolphin:
   - texture packs (tex1_... .png / .dds),
   - Riivolution disc mods (riivolution\*.xml with the files they name),
   - plain disc mods (a "files" folder laid out like the disc's),
   - Gecko / Action Replay codes (Dolphin's GameSettings .ini, a .txt of codes, or a .gct).
   A recomp that reads mods itself (SportsRecomp 0.2.0 and later) runs them and says which parts it can't: what
   changes the game's program, since that is already translated. For those, and for recomps that don't read mods
   yet, the game can be played in Dolphin instead: the hub gives Dolphin a folder of its own (-u), with the player's
   Dolphin settings copied in, the mods set up the way Dolphin takes them (textures under Load\Textures, codes in
   GameSettings, Riivolution through a game mod descriptor), and the recomp's save, which comes back when Dolphin
   closes. Included by hub.c. */

#define MAX_MODS 64
typedef struct {
    wchar_t name[MAX_PATH];
    BOOL on;
    int textures, dds, riivolution, code_files, plain_files;
    int recomp_parts, dolphin_parts; /* from the recomp's own check: what it runs, and what needs Dolphin */
    BOOL checked;
} ModEntry;
static ModEntry g_mods[MAX_MODS];
static int g_nmods;
static BOOL g_filling_mods;
#define WM_DOLPHIN_DONE (WM_APP + 30) /* lParam: malloc'd text */
static volatile LONG g_dolphin_running;
static BOOL g_dolphin_dry_run; /* --test-dolphin-setup */

static void mods_dir(int game, wchar_t* out) {
    wchar_t d[MAX_PATH];
    game_dir(game, d);
    path_join(out, d, L"mods");
}
static const char* game_title_id(int game) { /* the title's ID as Dolphin names its save and settings */
    const wchar_t* id = game_id(game);
    static char out[8];
    for (int i = 0; i < 6; i++) out[i] = id ? (char)id[i] : '?';
    out[6] = 0;
    return out;
}
/* The recomp reads mods itself from this version on. */
/* The built game reads mods when its program knows --check-mods: asking a game that doesn't would start it. The
   answer is kept per build (its size and time). */
static BOOL recomp_reads_mods(int game) {
    static struct { FILETIME when; DWORD size; BOOL yes; } seen[NGAMES];
    if (game_state(game) != BUILT) return FALSE;
    wchar_t d[MAX_PATH], exe[MAX_PATH];
    game_dir(game, d);
    _snwprintf(exe, MAX_PATH, L"%s\\%s-Game.exe", d, GAMES[game].repo);
    WIN32_FILE_ATTRIBUTE_DATA a;
    if (!GetFileAttributesExW(exe, GetFileExInfoStandard, &a)) return FALSE;
    if (seen[game].size == a.nFileSizeLow && !CompareFileTime(&seen[game].when, &a.ftLastWriteTime)) return seen[game].yes;
    BOOL yes = FALSE;
    HANDLE f = CreateFileW(exe, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, NULL);
    if (f != INVALID_HANDLE_VALUE) {
        static char buf[1 << 20];
        const char* want = "--check-mods";
        size_t wl = strlen(want), keep = 0;
        DWORD got;
        while (!yes && ReadFile(f, buf + keep, (DWORD)(sizeof buf - keep), &got, NULL) && got) {
            size_t n = keep + got;
            for (size_t i = 0; i + wl <= n; i++)
                if (buf[i] == '-' && !memcmp(buf + i, want, wl)) { yes = TRUE; break; }
            keep = n < wl ? n : wl - 1;
            memmove(buf, buf + n - keep, keep);
        }
        CloseHandle(f);
    }
    seen[game].when = a.ftLastWriteTime;
    seen[game].size = a.nFileSizeLow;
    seen[game].yes = yes;
    return yes;
}
static BOOL dolphin_mode(int game) {
    char key[64];
    wchar_t v[8] = L"";
    hub_key(key, "dolphin", game);
    hub_get(key, v, 8);
    return v[0] == L'1';
}

/* ---- what a mod holds ---- */
static BOOL ends_with_i(const wchar_t* s, const wchar_t* tail) {
    size_t a = wcslen(s), b = wcslen(tail);
    return a >= b && !_wcsicmp(s + a - b, tail);
}
static BOOL file_has(const wchar_t* path, const char* what) {
    DWORD n = 0;
    char* t = read_file(path, &n);
    BOOL yes = t && strstr(t, what) != NULL;
    free(t);
    return yes;
}
static void scan_mod(const wchar_t* dir, ModEntry* m, int depth) {
    wchar_t pattern[MAX_PATH];
    path_join(pattern, dir, L"*");
    WIN32_FIND_DATAW f;
    HANDLE h = FindFirstFileW(pattern, &f);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        if (!wcscmp(f.cFileName, L".") || !wcscmp(f.cFileName, L"..")) continue;
        wchar_t full[MAX_PATH];
        path_join(full, dir, f.cFileName);
        if (f.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            if (depth == 0 && !_wcsicmp(f.cFileName, L"files")) m->plain_files = 1;
            if (depth < 12) scan_mod(full, m, depth + 1);
            continue;
        }
        const wchar_t* n = f.cFileName;
        if (!_wcsnicmp(n, L"tex1_", 5) && ends_with_i(n, L".png")) m->textures++;
        else if (!_wcsnicmp(n, L"tex1_", 5) && ends_with_i(n, L".dds")) m->dds++;
        else if (ends_with_i(n, L".xml") && file_has(full, "<wiidisc")) m->riivolution++;
        else if (ends_with_i(n, L".gct")) m->code_files++;
        else if (ends_with_i(n, L".ini") && (file_has(full, "[Gecko]") || file_has(full, "[ActionReplay]") || file_has(full, "[OnFrame]"))) m->code_files++;
        else if (ends_with_i(n, L".txt") && file_has(full, "$") && _wcsnicmp(n, L"readme", 6) != 0) m->code_files++;
    } while (FindNextFileW(h, &f));
    FindClose(h);
}

/* The disc the recomp unpacked: its launcher's "game" setting, or game\DATA. */
static void unpacked_disc(int game, wchar_t* out) {
    wchar_t d[MAX_PATH], ini[MAX_PATH], v[MAX_PATH] = L"";
    game_dir(game, d);
    path_join(ini, d, L"launcher.ini");
    ini_get(ini, "game", v, MAX_PATH);
    if (!v[0]) path_join(out, d, L"game\\DATA");
    else if (v[1] == L':' || v[0] == L'\\') wcscpy(out, v);
    else path_join(out, d, v);
}

/* The recomp's own verdict on each mod: its "Mods: <name>: N textures, N disc files, N codes, N memory patches
   [; parts need Dolphin]" lines (--check-mods 2). */
static void check_with_recomp(int game) {
    wchar_t d[MAX_PATH], exe[MAX_PATH], data[MAX_PATH], out[MAX_PATH], md[MAX_PATH], cmd[2048];
    game_dir(game, d);
    _snwprintf(exe, MAX_PATH, L"%s\\%s-Game.exe", d, GAMES[game].repo);
    unpacked_disc(game, data);
    path_join(out, d, L"analysis\\mods-check.txt");
    mods_dir(game, md);
    wchar_t an[MAX_PATH];
    path_join(an, d, L"analysis");
    CreateDirectoryW(an, NULL);
    _snwprintf(cmd, 2048, L"\"%s\" --check-mods 2 --mods \"%s\" --game \"%s\" --report \"%s\"", exe, md, data, out);
    if (run_hidden(cmd, d, NULL, 20000) != 0) return;
    DWORD n = 0;
    char* t = read_file(out, &n);
    if (!t) return;
    for (char* line = strtok(t, "\r\n"); line; line = strtok(NULL, "\r\n")) {
        if (strncmp(line, "Mods: ", 6)) continue;
        char* tail = strstr(line, " textures, ");
        if (!tail) continue;
        char* colon = tail; /* back over the number to the ": " before it */
        while (colon > line + 6 && colon[-1] != ':') colon--;
        if (colon <= line + 6) continue;
        unsigned tex = 0, files = 0, codes = 0, patches = 0;
        sscanf(colon + 1, " %u textures, %u disc files, %u codes, %u memory patches", &tex, &files, &codes, &patches);
        wchar_t* name = from_utf8(line + 6, (int)(colon - 1 - (line + 6)));
        for (int i = 0; i < g_nmods; i++)
            if (!wcscmp(g_mods[i].name, name)) {
                g_mods[i].checked = TRUE;
                g_mods[i].recomp_parts = (int)(tex + files + codes + patches);
                g_mods[i].dolphin_parts = strstr(line, "need Dolphin") ? 1 : 0;
            }
        free(name);
    }
    free(t);
}

static void load_mods(int game) {
    g_nmods = 0;
    wchar_t md[MAX_PATH], pattern[MAX_PATH];
    mods_dir(game, md);
    path_join(pattern, md, L"*");
    WIN32_FIND_DATAW f;
    HANDLE h = FindFirstFileW(pattern, &f);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if (!(f.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || f.cFileName[0] == L'.' || g_nmods == MAX_MODS) continue;
            ModEntry* m = &g_mods[g_nmods++];
            memset(m, 0, sizeof *m);
            wcsncpy(m->name, f.cFileName, MAX_PATH - 1);
            wchar_t dir[MAX_PATH], off[MAX_PATH];
            path_join(dir, md, f.cFileName);
            path_join(off, dir, L"disabled");
            m->on = !file_exists(off);
            scan_mod(dir, m, 0);
        } while (FindNextFileW(h, &f));
        FindClose(h);
    }
    for (int i = 0; i < g_nmods; i++) /* in name order, as the game takes them */
        for (int j = i + 1; j < g_nmods; j++)
            if (_wcsicmp(g_mods[j].name, g_mods[i].name) < 0) { ModEntry t = g_mods[i]; g_mods[i] = g_mods[j]; g_mods[j] = t; }
    if (g_nmods && recomp_reads_mods(game)) check_with_recomp(game);
}

static void mod_what(const ModEntry* m, wchar_t* out, int cap) {
    out[0] = 0;
    wchar_t part[96];
    if (m->textures || m->dds) { _snwprintf(part, 96, L"Texture pack (%d)", m->textures + m->dds); wcscat(out, part); }
    if (m->riivolution) { if (out[0]) wcscat(out, L", "); wcscat(out, L"Riivolution disc mod"); }
    else if (m->plain_files) { if (out[0]) wcscat(out, L", "); wcscat(out, L"Disc files"); }
    if (m->code_files) { if (out[0]) wcscat(out, L", "); wcscat(out, L"Cheat codes"); }
    if (!out[0]) wcsncpy(out, L"Nothing a game uses found", cap - 1);
}
static void mod_where(int game, const ModEntry* m, wchar_t* out, int cap) {
    if (!recomp_reads_mods(game)) wcsncpy(out, L"Dolphin", cap - 1);
    else if (m->dds) wcsncpy(out, L"Dolphin (DDS textures)", cap - 1);
    else if (!m->checked) wcsncpy(out, L"Recomp", cap - 1);
    else if (m->dolphin_parts && !m->recomp_parts) wcsncpy(out, L"Dolphin only", cap - 1);
    else if (m->dolphin_parts) wcsncpy(out, L"Recomp, part Dolphin", cap - 1);
    else wcsncpy(out, L"Recomp", cap - 1);
}

/* ---- the list on the Mods page ---- */
static void fill_mod_list(void) {
    HWND lv = ctl(ID_MLIST);
    g_filling_mods = TRUE;
    ListView_DeleteAllItems(lv);
    for (int i = 0; i < g_nmods; i++) {
        LVITEMW it = {LVIF_TEXT};
        it.iItem = i;
        it.pszText = g_mods[i].name;
        ListView_InsertItem(lv, &it);
        wchar_t what[200], where[96];
        mod_what(&g_mods[i], what, 200);
        mod_where(g_mods_game, &g_mods[i], where, 96);
        ListView_SetItemText(lv, i, 1, what);
        ListView_SetItemText(lv, i, 2, where);
        ListView_SetCheckState(lv, i, g_mods[i].on);
    }
    g_filling_mods = FALSE;
}

static void mods_page_text(void) {
    int g = g_mods_game, on = 0, dolphin_needed = 0;
    for (int i = 0; i < g_nmods; i++) {
        on += g_mods[i].on;
        wchar_t where[96];
        mod_where(g, &g_mods[i], where, 96);
        if (g_mods[i].on && !wcsncmp(where, L"Dolphin", 7)) dolphin_needed++;
    }
    wchar_t t[700];
    _snwprintf(t, 160, L"Mods for %s", GAMES[g].title);
    SetWindowTextW(ctl(ID_MTITLE), t);
    if (!g_nmods)
        _snwprintf(t, 700, L"No mods yet. Add one from a .zip or a folder: a texture pack, a Riivolution mod, or cheat codes "
                           L"made for Dolphin.");
    else
        _snwprintf(t, 700, L"%d of %d on. Tick a mod to use it.%s", on, g_nmods,
                   recomp_reads_mods(g) ? L"" : L" This recomp doesn't read mods yet: they play in Dolphin.");
    SetWindowTextW(ctl(ID_MBLURB), t);
    SendMessageW(ctl(ID_MDOLPHIN), BM_SETCHECK, dolphin_mode(g) ? BST_CHECKED : BST_UNCHECKED, 0);
    wchar_t exe[MAX_PATH];
    BOOL have = FALSE;
    {
        wchar_t tool[MAX_PATH];
        if (find_dolphin_tool(tool)) {
            wcscpy(exe, tool);
            wchar_t* s = wcsrchr(exe, L'\\');
            if (s) wcscpy(s + 1, L"Dolphin.exe");
            have = file_exists(exe);
        }
    }
    if (!have)
        _snwprintf(t, 700, L"Dolphin.exe wasn't found next to DolphinTool.exe. Set DolphinTool.exe on the game's page to the "
                           L"one in your Dolphin folder.");
    else if (dolphin_mode(g))
        _snwprintf(t, 700, L"Play starts Dolphin with these mods and your save from the recomp; the save comes back when "
                           L"Dolphin closes. Dolphin: %s", exe);
    else if (dolphin_needed)
        _snwprintf(t, 700, L"%d mod%s on need%s Dolphin for some or all of %s. Tick the box above to play this game in Dolphin.",
                   dolphin_needed, dolphin_needed == 1 ? L"" : L"s", dolphin_needed == 1 ? L"s" : L"", dolphin_needed == 1 ? L"it" : L"them");
    else
        _snwprintf(t, 700, L"The recomp runs every mod that's on. Dolphin is there for mods that change the game's program "
                           L"(assembly codes, code patches).");
    SetWindowTextW(ctl(ID_MDOLPHINNOTE), t);
}

static void open_mods(int game) {
    g_mods_game = game;
    wchar_t md[MAX_PATH];
    mods_dir(game, md);
    if (game_state(game) != NOT_INSTALLED) CreateDirectoryW(md, NULL);
    HCURSOR old = SetCursor(LoadCursor(NULL, IDC_WAIT));
    load_mods(game);
    SetCursor(old);
}

static void set_mod_on(int index, BOOL on) {
    if (index < 0 || index >= g_nmods || g_mods[index].on == on) return;
    wchar_t md[MAX_PATH], dir[MAX_PATH], off[MAX_PATH];
    mods_dir(g_mods_game, md);
    path_join(dir, md, g_mods[index].name);
    path_join(off, dir, L"disabled");
    if (on) DeleteFileW(off);
    else write_file(off, "Switched off in Recomp Hub. Delete this file, or tick the mod there, to switch it on.\r\n", 84);
    g_mods[index].on = on;
    mods_page_text();
}

/* A copy of a folder, file by file. */
static BOOL copy_tree(const wchar_t* from, const wchar_t* to) {
    CreateDirectoryW(to, NULL);
    wchar_t pattern[MAX_PATH];
    path_join(pattern, from, L"*");
    WIN32_FIND_DATAW f;
    HANDLE h = FindFirstFileW(pattern, &f);
    if (h == INVALID_HANDLE_VALUE) return FALSE;
    BOOL ok = TRUE;
    do {
        if (!wcscmp(f.cFileName, L".") || !wcscmp(f.cFileName, L"..")) continue;
        wchar_t a[MAX_PATH], b[MAX_PATH];
        path_join(a, from, f.cFileName);
        path_join(b, to, f.cFileName);
        if (f.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) ok = copy_tree(a, b) && ok;
        else ok = CopyFileW(a, b, FALSE) && ok;
    } while (FindNextFileW(h, &f));
    FindClose(h);
    return ok;
}

/* A folder that only holds one folder: that one is the mod (zips often wrap everything in one). */
static void hoist_single_folder(const wchar_t* dir) {
    wchar_t pattern[MAX_PATH], only[MAX_PATH] = L"";
    path_join(pattern, dir, L"*");
    WIN32_FIND_DATAW f;
    HANDLE h = FindFirstFileW(pattern, &f);
    if (h == INVALID_HANDLE_VALUE) return;
    int dirs = 0, files = 0;
    do {
        if (!wcscmp(f.cFileName, L".") || !wcscmp(f.cFileName, L"..")) continue;
        if (f.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) { dirs++; wcsncpy(only, f.cFileName, MAX_PATH - 1); }
        else files++;
    } while (FindNextFileW(h, &f));
    FindClose(h);
    /* a folder named like a part of a mod (riivolution, files, a game ID) is the mod's own layout: keep it */
    if (dirs != 1 || files || !_wcsicmp(only, L"riivolution") || !_wcsicmp(only, L"files") || wcslen(only) == 6) return;
    wchar_t inner[MAX_PATH], tmp[MAX_PATH];
    path_join(inner, dir, only);
    _snwprintf(tmp, MAX_PATH, L"%s~", dir);
    if (!MoveFileW(inner, tmp)) return;
    RemoveDirectoryW(dir);
    MoveFileW(tmp, dir);
}

/* A free folder name for a new mod. */
static void new_mod_folder(const wchar_t* want, wchar_t* out) {
    wchar_t md[MAX_PATH], base[MAX_PATH];
    mods_dir(g_mods_game, md);
    CreateDirectoryW(md, NULL);
    wcsncpy(base, want, MAX_PATH - 1);
    base[MAX_PATH - 1] = 0;
    for (wchar_t* p = base; *p; p++)
        if (wcschr(L"<>:\"/\\|?*", *p)) *p = L'_';
    path_join(out, md, base);
    for (int n = 2; dir_exists(out) && n < 100; n++) {
        wchar_t name[MAX_PATH];
        _snwprintf(name, MAX_PATH, L"%s (%d)", base, n);
        path_join(out, md, name);
    }
}

static void add_mod_file(void) {
    wchar_t file[MAX_PATH] = L"";
    if (!pick_file(L"Mods (.zip, cheat codes .ini .txt .gct)\0*.zip;*.ini;*.txt;*.gct\0All files\0*.*\0", file)) return;
    const wchar_t* name = wcsrchr(file, L'\\') ? wcsrchr(file, L'\\') + 1 : file;
    wchar_t stem[MAX_PATH], dest[MAX_PATH];
    wcsncpy(stem, name, MAX_PATH - 1);
    stem[MAX_PATH - 1] = 0;
    wchar_t* dot = wcsrchr(stem, L'.');
    BOOL zip = ends_with_i(name, L".zip");
    if (dot && zip) *dot = 0;
    new_mod_folder(zip ? stem : (dot ? (*dot = 0, stem) : stem), dest);
    CreateDirectoryW(dest, NULL);
    BOOL ok;
    if (zip) {
        wchar_t tar[MAX_PATH], cmd[2048];
        GetSystemDirectoryW(tar, MAX_PATH);
        wcscat(tar, L"\\tar.exe");
        _snwprintf(cmd, 2048, L"\"%s\" -xf \"%s\" -C \"%s\"", tar, file, dest);
        HCURSOR old = SetCursor(LoadCursor(NULL, IDC_WAIT));
        ok = run_hidden(cmd, dest, NULL, 600000) == 0;
        SetCursor(old);
        if (ok) hoist_single_folder(dest);
    } else {
        wchar_t to[MAX_PATH];
        path_join(to, dest, name);
        ok = CopyFileW(file, to, FALSE);
    }
    if (!ok) {
        remove_tree(dest);
        MessageBoxW(g_wnd, L"That mod couldn't be unpacked. Is the .zip complete? (A .rar or .7z has to be unpacked first, "
                           L"then added as a folder.)", L"Recomp Hub", MB_ICONWARNING);
    }
    open_mods(g_mods_game);
    fill_mod_list();
    mods_page_text();
}

static void add_mod_folder(void) {
    wchar_t from[MAX_PATH] = L"", dest[MAX_PATH];
    if (!pick_folder(from)) return;
    const wchar_t* name = wcsrchr(from, L'\\') ? wcsrchr(from, L'\\') + 1 : from;
    new_mod_folder(name, dest);
    HCURSOR old = SetCursor(LoadCursor(NULL, IDC_WAIT));
    BOOL ok = copy_tree(from, dest);
    SetCursor(old);
    if (!ok) MessageBoxW(g_wnd, L"Some of that folder's files couldn't be copied.", L"Recomp Hub", MB_ICONWARNING);
    open_mods(g_mods_game);
    fill_mod_list();
    mods_page_text();
}

static void remove_selected_mod(void) {
    int i = ListView_GetNextItem(ctl(ID_MLIST), -1, LVNI_SELECTED);
    if (i < 0 || i >= g_nmods) {
        MessageBoxW(g_wnd, L"Click a mod in the list first.", L"Recomp Hub", MB_ICONINFORMATION);
        return;
    }
    wchar_t q[600];
    _snwprintf(q, 600, L"Delete the mod \"%s\" and its files from this game?", g_mods[i].name);
    if (MessageBoxW(g_wnd, q, L"Recomp Hub", MB_YESNO | MB_ICONQUESTION) != IDYES) return;
    wchar_t md[MAX_PATH], dir[MAX_PATH];
    mods_dir(g_mods_game, md);
    path_join(dir, md, g_mods[i].name);
    remove_tree(dir);
    open_mods(g_mods_game);
    fill_mod_list();
    mods_page_text();
}

/* ======================= Dolphin ======================= */

/* The player's own Dolphin settings: a portable Dolphin's User folder, or the usual places. */
static BOOL main_dolphin_user(const wchar_t* exe, wchar_t* out) {
    wchar_t d[MAX_PATH], t[MAX_PATH];
    wcscpy(d, exe);
    wchar_t* s = wcsrchr(d, L'\\');
    if (s) *s = 0;
    path_join(t, d, L"portable.txt");
    if (file_exists(t)) { path_join(out, d, L"User"); return TRUE; }
    wchar_t base[MAX_PATH];
    if (SUCCEEDED(SHGetFolderPathW(NULL, CSIDL_APPDATA, NULL, 0, base))) {
        path_join(out, base, L"Dolphin Emulator");
        if (dir_exists(out)) return TRUE;
    }
    if (SUCCEEDED(SHGetFolderPathW(NULL, CSIDL_PERSONAL, NULL, 0, base))) {
        path_join(out, base, L"Dolphin Emulator");
        if (dir_exists(out)) return TRUE;
    }
    return FALSE;
}

/* The recomp's save folder: its launcher's "nand" setting, or "save". */
static void recomp_save(int game, wchar_t* out) {
    wchar_t d[MAX_PATH], ini[MAX_PATH], v[MAX_PATH] = L"";
    game_dir(game, d);
    path_join(ini, d, L"launcher.ini");
    ini_get(ini, "nand", v, MAX_PATH);
    if (!v[0]) path_join(out, d, L"save");
    else if (v[1] == L':' || v[0] == L'\\') wcscpy(out, v);
    else path_join(out, d, v);
}

static void copy_save_part(const wchar_t* from_root, const wchar_t* to_root, const char* game_hex) {
    wchar_t rel[128], a[MAX_PATH], b[MAX_PATH];
    _snwprintf(rel, 128, L"title\\00010000\\%hs\\data", game_hex);
    path_join(a, from_root, rel);
    path_join(b, to_root, rel);
    if (dir_exists(a)) {
        SHCreateDirectoryExW(NULL, b, NULL);
        copy_tree(a, b);
    }
    path_join(a, from_root, L"shared2\\menu\\FaceLib\\RFL_DB.dat");
    path_join(b, to_root, L"shared2\\menu\\FaceLib");
    if (file_exists(a)) {
        SHCreateDirectoryExW(NULL, b, NULL);
        path_join(b, to_root, L"shared2\\menu\\FaceLib\\RFL_DB.dat");
        CopyFileW(a, b, FALSE);
    }
}

/* Text helpers for building Dolphin's files. */
typedef struct { char* s; size_t n, cap; } Buf;
static void bput(Buf* b, const char* t) {
    size_t k = strlen(t);
    if (b->n + k + 1 > b->cap) { b->cap = (b->n + k + 1) * 2; b->s = realloc(b->s, b->cap); }
    memcpy(b->s + b->n, t, k + 1);
    b->n += k;
}
static void bputw(Buf* b, const wchar_t* w) { char* u = to_utf8(w); bput(b, u); free(u); }
static void bjson(Buf* b, const wchar_t* w) { /* a JSON string's inside */
    char* u = to_utf8(w);
    for (char* p = u; *p; p++) {
        char c[3] = {*p, 0, 0};
        if (*p == '\\' || *p == '"') { c[0] = '\\'; c[1] = *p; }
        bput(b, c);
    }
    free(u);
}

/* Codes from every mod that's on, as one GameSettings .ini: each section's lines together. */
typedef struct { Buf gecko, gecko_on, ar, ar_on, onframe, onframe_on; } Codes;
static void take_ini_codes(Codes* c, const char* text) {
    struct { const char* name; Buf* body; Buf* on; } sec[] = {
        {"[Gecko]", &c->gecko, &c->gecko_on}, {"[ActionReplay]", &c->ar, &c->ar_on}, {"[OnFrame]", &c->onframe, &c->onframe_on}};
    for (int s = 0; s < 3; s++) {
        const char* at = strstr(text, sec[s].name);
        if (!at) continue;
        char enabled[40];
        snprintf(enabled, sizeof enabled, "%.*s_Enabled]", (int)strlen(sec[s].name) - 1, sec[s].name);
        const char* en = strstr(text, enabled);
        at = strchr(at, '\n');
        while (at && *at) {
            at++;
            if (*at == '[') break;
            const char* eol = strchr(at, '\n');
            size_t len = eol ? (size_t)(eol - at) : strlen(at);
            char line[512];
            snprintf(line, sizeof line, "%.*s", (int)(len < 511 ? len : 511), at);
            char* cr = strchr(line, '\r');
            if (cr) *cr = 0;
            bput(sec[s].body, line);
            bput(sec[s].body, "\r\n");
            if (!en && line[0] == '$') { /* no _Enabled list: every code is on */
                char name[512];
                snprintf(name, sizeof name, "%s", line);
                char* tag = strchr(name, '[');
                if (tag) *tag = 0;
                for (size_t k = strlen(name); k && name[k - 1] == ' '; k--) name[k - 1] = 0;
                bput(sec[s].on, name);
                bput(sec[s].on, "\r\n");
            }
            at = eol;
        }
        if (en) { /* its own _Enabled list */
            const char* p = strchr(en, '\n');
            while (p && *p) {
                p++;
                if (*p == '[') break;
                const char* eol = strchr(p, '\n');
                size_t len = eol ? (size_t)(eol - p) : strlen(p);
                char line[512];
                snprintf(line, sizeof line, "%.*s", (int)(len < 511 ? len : 511), p);
                char* cr = strchr(line, '\r');
                if (cr) *cr = 0;
                if (line[0] == '$') { bput(sec[s].on, line); bput(sec[s].on, "\r\n"); }
                p = eol;
            }
        }
    }
}
static void take_code_file(Codes* c, const wchar_t* path) {
    DWORD n = 0;
    char* t = read_file(path, &n);
    if (!t) return;
    if (ends_with_i(path, L".ini")) {
        take_ini_codes(c, t);
    } else if (ends_with_i(path, L".txt")) { /* a list of Gecko codes: all on */
        for (char* line = strtok(t, "\r\n"); line; line = strtok(NULL, "\r\n")) {
            bput(&c->gecko, line);
            bput(&c->gecko, "\r\n");
            if (line[0] == '$') {
                char name[512];
                snprintf(name, sizeof name, "%s", line);
                char* tag = strchr(name, '[');
                if (tag) *tag = 0;
                for (size_t k = strlen(name); k && name[k - 1] == ' '; k--) name[k - 1] = 0;
                bput(&c->gecko_on, name);
                bput(&c->gecko_on, "\r\n");
            }
        }
    } else if (ends_with_i(path, L".gct") && n > 16) { /* the binary list: one code */
        const wchar_t* name = wcsrchr(path, L'\\') ? wcsrchr(path, L'\\') + 1 : path;
        bput(&c->gecko, "$");
        bputw(&c->gecko, name);
        bput(&c->gecko, "\r\n");
        bput(&c->gecko_on, "$");
        bputw(&c->gecko_on, name);
        bput(&c->gecko_on, "\r\n");
        for (DWORD i = 8; i + 8 <= n; i += 8) {
            const unsigned char* w = (const unsigned char*)t + i;
            unsigned a = (unsigned)w[0] << 24 | w[1] << 16 | w[2] << 8 | w[3], b = (unsigned)w[4] << 24 | w[5] << 16 | w[6] << 8 | w[7];
            if (a == 0xF0000000u) break;
            char line[32];
            snprintf(line, sizeof line, "%08X %08X\r\n", a, b);
            bput(&c->gecko, line);
        }
    }
    free(t);
}

/* Each option in a Riivolution .xml with its default choice (or its first), as Dolphin's game mod descriptor lists
   them. */
static void riivolution_options(Buf* json, const char* xml) {
    const char* p = xml;
    char section[256] = "";
    int first = 1;
    while ((p = strchr(p, '<'))) {
        p++;
        BOOL is_section = !strncmp(p, "section", 7) && (p[7] == ' ' || p[7] == '>' || p[7] == '\t');
        BOOL is_option = !strncmp(p, "option", 6) && (p[6] == ' ' || p[6] == '>' || p[6] == '\t'); /* not <options> */
        if (is_section || is_option) {
            const char* end = strchr(p, '>');
            if (!end) break;
            char tag[1024];
            snprintf(tag, sizeof tag, "%.*s", (int)(end - p < 1023 ? end - p : 1023), p);
            char name[256] = "", def[16] = "";
            char* n = strstr(tag, "name=");
            if (n && (n[5] == '"' || n[5] == '\'')) {
                char q = n[5];
                char* e = strchr(n + 6, q);
                if (e) snprintf(name, sizeof name, "%.*s", (int)(e - n - 6), n + 6);
            }
            char* d = strstr(tag, "default=");
            if (d && (d[8] == '"' || d[8] == '\'')) {
                char q = d[8];
                char* e = strchr(d + 9, q);
                if (e) snprintf(def, sizeof def, "%.*s", (int)(e - d - 9), d + 9);
            }
            if (is_section) {
                snprintf(section, sizeof section, "%s", name);
            } else {
                int choice = def[0] ? atoi(def) : 1;
                char line[700];
                snprintf(line, sizeof line, "%s{\"section-name\":\"", first ? "" : ",");
                bput(json, line);
                for (char* c = section; *c; c++) { char t2[3] = {*c, 0, 0}; if (*c == '"' || *c == '\\') { t2[0] = '\\'; t2[1] = *c; } bput(json, t2); }
                bput(json, "\",\"option-name\":\"");
                for (char* c = name; *c; c++) { char t2[3] = {*c, 0, 0}; if (*c == '"' || *c == '\\') { t2[0] = '\\'; t2[1] = *c; } bput(json, t2); }
                snprintf(line, sizeof line, "\",\"choice\":%d}", choice);
                bput(json, line);
                first = 0;
            }
        }
    }
}

typedef struct {
    Buf json_patches;
    Codes codes;
    int textures, patches;
    wchar_t user[MAX_PATH], tex_dir[MAX_PATH], riiv_dir[MAX_PATH];
} DolphinSetup;

static void find_riivolution(DolphinSetup* s, const wchar_t* dir, const wchar_t* mod_root) {
    wchar_t pattern[MAX_PATH];
    path_join(pattern, dir, L"*");
    WIN32_FIND_DATAW f;
    HANDLE h = FindFirstFileW(pattern, &f);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        if (!wcscmp(f.cFileName, L".") || !wcscmp(f.cFileName, L"..")) continue;
        wchar_t full[MAX_PATH];
        path_join(full, dir, f.cFileName);
        if (f.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) { find_riivolution(s, full, mod_root); continue; }
        if (ends_with_i(f.cFileName, L".xml") && file_has(full, "<wiidisc")) {
            /* the SD card's root: the folder holding "riivolution" */
            wchar_t root[MAX_PATH];
            wcscpy(root, dir);
            wchar_t* last = wcsrchr(root, L'\\');
            if (last && !_wcsicmp(last + 1, L"riivolution")) *last = 0;
            else wcscpy(root, mod_root);
            DWORD n = 0;
            char* x = read_file(full, &n);
            bput(&s->json_patches, s->patches ? "," : "");
            bput(&s->json_patches, "{\"xml\":\"");
            bjson(&s->json_patches, full);
            bput(&s->json_patches, "\",\"root\":\"");
            bjson(&s->json_patches, root);
            bput(&s->json_patches, "\",\"options\":[");
            if (x) riivolution_options(&s->json_patches, x);
            bput(&s->json_patches, "]}");
            free(x);
            s->patches++;
        } else if ((ends_with_i(f.cFileName, L".ini") || ends_with_i(f.cFileName, L".gct") ||
                    (ends_with_i(f.cFileName, L".txt") && _wcsnicmp(f.cFileName, L"readme", 6)))) {
            take_code_file(&s->codes, full);
        }
    } while (FindNextFileW(h, &f));
    FindClose(h);
}

/* A plain disc mod ("files" folder) for Dolphin: a Riivolution .xml of our own that swaps the whole folder in. */
static void plain_files_mod(DolphinSetup* s, const wchar_t* mod_dir, const wchar_t* name) {
    wchar_t files[MAX_PATH], xml[MAX_PATH], file_name[MAX_PATH];
    path_join(files, mod_dir, L"files");
    if (!dir_exists(files)) return;
    SHCreateDirectoryExW(NULL, s->riiv_dir, NULL);
    _snwprintf(file_name, MAX_PATH, L"%s.xml", name);
    path_join(xml, s->riiv_dir, file_name);
    const char* body =
        "<wiidisc version=\"1\">\r\n  <options>\r\n    <section name=\"Recomp Hub\">\r\n"
        "      <option name=\"Disc files\" default=\"1\"><choice name=\"On\"><patch id=\"files\"/></choice></option>\r\n"
        "    </section>\r\n  </options>\r\n  <patch id=\"files\">\r\n    <folder external=\"/files\" disc=\"/\" recursive=\"true\"/>\r\n"
        "  </patch>\r\n</wiidisc>\r\n";
    write_file(xml, body, (DWORD)strlen(body));
    DWORD n = 0;
    char* x = read_file(xml, &n);
    bput(&s->json_patches, s->patches ? "," : "");
    bput(&s->json_patches, "{\"xml\":\"");
    bjson(&s->json_patches, xml);
    bput(&s->json_patches, "\",\"root\":\"");
    bjson(&s->json_patches, mod_dir);
    bput(&s->json_patches, "\",\"options\":[");
    if (x) riivolution_options(&s->json_patches, x);
    bput(&s->json_patches, "]}");
    free(x);
    s->patches++;
}

/* Empties a folder of the junctions this hub made in it, never following one: what they point at stays. */
static void unlink_junctions(const wchar_t* dir) {
    wchar_t pattern[MAX_PATH];
    path_join(pattern, dir, L"*");
    WIN32_FIND_DATAW f;
    HANDLE h = FindFirstFileW(pattern, &f);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        if (!wcscmp(f.cFileName, L".") || !wcscmp(f.cFileName, L"..")) continue;
        wchar_t full[MAX_PATH];
        path_join(full, dir, f.cFileName);
        if (f.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) RemoveDirectoryW(full); /* the link only */
    } while (FindNextFileW(h, &f));
    FindClose(h);
}

/* A directory junction (no administrator needed): Dolphin sees the texture pack without it being copied. */
static BOOL junction(const wchar_t* link, const wchar_t* target) {
    wchar_t cmd[2048];
    _snwprintf(cmd, 2048, L"cmd.exe /c mklink /J \"%s\" \"%s\"", link, target);
    return run_hidden(cmd, NULL, NULL, 15000) == 0;
}

typedef struct { int game; wchar_t exe[MAX_PATH], user[MAX_PATH], save[MAX_PATH], args[4096]; char hex[12]; } DolphinRun;

static DWORD WINAPI dolphin_job(LPVOID arg) {
    DolphinRun* r = arg;
    STARTUPINFOW si = {sizeof si};
    PROCESS_INFORMATION pi;
    wchar_t* cmd = wdup_printf(L"\"%s\" %s", r->exe, r->args);
    wchar_t dir[MAX_PATH];
    wcscpy(dir, r->exe);
    wchar_t* s = wcsrchr(dir, L'\\');
    if (s) *s = 0;
    BOOL ok = CreateProcessW(NULL, cmd, NULL, NULL, FALSE, 0, NULL, dir, &si, &pi);
    free(cmd);
    wchar_t* msg;
    if (!ok) {
        msg = wdup_printf(L"Dolphin didn't start (error %lu).", GetLastError());
    } else {
        WaitForSingleObject(pi.hProcess, INFINITE);
        CloseHandle(pi.hProcess);
        CloseHandle(pi.hThread);
        /* the save back to the recomp, after keeping the recomp's in save-backups */
        wchar_t wii[MAX_PATH], d[MAX_PATH], backup[MAX_PATH], stamp[64];
        SYSTEMTIME t;
        GetLocalTime(&t);
        _snwprintf(stamp, 64, L"save-backups\\%04d-%02d-%02d_%02d-%02d-%02d before Dolphin", t.wYear, t.wMonth, t.wDay, t.wHour,
                   t.wMinute, t.wSecond);
        game_dir(r->game, d);
        path_join(backup, d, stamp);
        SHCreateDirectoryExW(NULL, backup, NULL);
        copy_save_part(r->save, backup, r->hex);
        path_join(wii, r->user, L"Wii");
        copy_save_part(wii, r->save, r->hex);
        msg = wdup_printf(L"Dolphin closed. Your save is back in the recomp (the one from before is in %s).", stamp);
    }
    InterlockedExchange(&g_dolphin_running, 0);
    PostMessageW(g_wnd, WM_DOLPHIN_DONE, 0, (LPARAM)msg);
    free(r);
    return 0;
}

/* Sets Dolphin's own folder up for this game and starts it. Returns a sentence if it couldn't. */
static wchar_t* play_with_dolphin(int game) {
    if (g_dolphin_running) return wdup_printf(L"Dolphin is already running a game from the hub.");
    wchar_t tool[MAX_PATH], exe[MAX_PATH];
    if (!find_dolphin_tool(tool)) return wdup_printf(L"Dolphin wasn't found: set DolphinTool.exe on the game's page.");
    wcscpy(exe, tool);
    wchar_t* sl = wcsrchr(exe, L'\\');
    if (sl) wcscpy(sl + 1, L"Dolphin.exe");
    if (!file_exists(exe)) return wdup_printf(L"Dolphin.exe isn't next to %s.", tool);
    /* the disc: the image the game was built from, or the files the recomp unpacked */
    wchar_t disc[MAX_PATH] = L"", d[MAX_PATH];
    char key[64];
    hub_key(key, "rom", game);
    hub_get(key, disc, MAX_PATH);
    game_dir(game, d);
    if (!disc[0] || (!file_exists(disc) && !dir_exists(disc))) unpacked_disc(game, disc);
    if (dir_exists(disc)) { /* Dolphin starts an unpacked disc from its sys\main.dol */
        wchar_t dol[MAX_PATH];
        path_join(dol, disc, L"sys\\main.dol");
        wcscpy(disc, dol);
    }
    if (!file_exists(disc)) return wdup_printf(L"The game's disc wasn't found: set your disc image on the game's page.");
    DolphinRun* r = calloc(1, sizeof *r);
    r->game = game;
    wcscpy(r->exe, exe);
    const char* id = game_title_id(game);
    snprintf(r->hex, sizeof r->hex, "%02x%02x%02x%02x", id[0], id[1], id[2], id[3]);
    /* Dolphin's own folder for this game, beside the hub */
    wchar_t base[MAX_PATH], user[MAX_PATH], main_user[MAX_PATH], sub[MAX_PATH];
    path_join(base, g_dir, L"Dolphin");
    path_join(user, base, GAMES[game].repo);
    SHCreateDirectoryExW(NULL, user, NULL);
    wcscpy(r->user, user);
    /* the player's settings (graphics, controllers, hotkeys) and Wii settings (paired Wii Remotes), each time */
    if (main_dolphin_user(exe, main_user)) {
        wchar_t a[MAX_PATH], b[MAX_PATH];
        path_join(a, main_user, L"Config");
        path_join(b, user, L"Config");
        if (dir_exists(a)) copy_tree(a, b);
        path_join(a, main_user, L"Wii\\shared2\\sys\\SYSCONF");
        path_join(b, user, L"Wii\\shared2\\sys");
        if (file_exists(a)) {
            SHCreateDirectoryExW(NULL, b, NULL);
            path_join(b, user, L"Wii\\shared2\\sys\\SYSCONF");
            CopyFileW(a, b, FALSE);
        }
    }
    /* the recomp's save in */
    recomp_save(game, r->save);
    path_join(sub, user, L"Wii");
    copy_save_part(r->save, sub, r->hex);
    /* the mods that are on */
    DolphinSetup s;
    memset(&s, 0, sizeof s);
    wchar_t tex_parent[MAX_PATH], id_w[8];
    for (int i = 0; i < 6; i++) id_w[i] = (wchar_t)id[i];
    id_w[6] = 0;
    path_join(tex_parent, user, L"Load\\Textures");
    path_join(s.tex_dir, tex_parent, id_w);
    unlink_junctions(s.tex_dir); /* never remove_tree here: it could follow a junction into the pack itself */
    path_join(s.riiv_dir, user, L"RecompHub-riivolution");
    remove_tree(s.riiv_dir);
    wchar_t md[MAX_PATH];
    mods_dir(game, md);
    load_mods(game);
    for (int i = 0; i < g_nmods; i++) {
        if (!g_mods[i].on) continue;
        wchar_t mod[MAX_PATH];
        path_join(mod, md, g_mods[i].name);
        if (g_mods[i].textures || g_mods[i].dds) {
            wchar_t link[MAX_PATH];
            SHCreateDirectoryExW(NULL, s.tex_dir, NULL);
            path_join(link, s.tex_dir, g_mods[i].name);
            if (junction(link, mod)) s.textures++;
        }
        int before = s.patches;
        find_riivolution(&s, mod, mod);
        if (s.patches == before && g_mods[i].plain_files) plain_files_mod(&s, mod, g_mods[i].name);
    }
    /* codes */
    wchar_t gs[MAX_PATH], ini[MAX_PATH], ini_name[32];
    path_join(gs, user, L"GameSettings");
    SHCreateDirectoryExW(NULL, gs, NULL);
    _snwprintf(ini_name, 32, L"%s.ini", id_w);
    path_join(ini, gs, ini_name);
    Buf out = {0};
    bput(&out, "");
    const struct { const char* name; Buf* b; } secs[] = {
        {"[Gecko]\r\n", &s.codes.gecko}, {"[Gecko_Enabled]\r\n", &s.codes.gecko_on}, {"[ActionReplay]\r\n", &s.codes.ar},
        {"[ActionReplay_Enabled]\r\n", &s.codes.ar_on}, {"[OnFrame]\r\n", &s.codes.onframe}, {"[OnFrame_Enabled]\r\n", &s.codes.onframe_on}};
    for (int k = 0; k < 6; k++)
        if (secs[k].b->n) { bput(&out, secs[k].name); bput(&out, secs[k].b->s); }
    if (out.n) write_file(ini, out.s, (DWORD)out.n);
    else DeleteFileW(ini);
    /* what Dolphin starts: the disc, or a game mod descriptor with the Riivolution patches */
    wchar_t launch[MAX_PATH];
    wcscpy(launch, disc);
    if (s.patches) {
        Buf j = {0};
        bput(&j, "{\"type\":\"dolphin-game-mod-descriptor\",\"version\":1,\"base-file\":\"");
        bjson(&j, disc);
        bput(&j, "\",\"display-name\":\"");
        bjson(&j, GAMES[game].title);
        bput(&j, " (mods)\",\"riivolution\":{\"patches\":[");
        bput(&j, s.json_patches.s);
        bput(&j, "]}}");
        path_join(launch, user, L"RecompHub-launch.json");
        write_file(launch, j.s, (DWORD)j.n);
        free(j.s);
    }
    _snwprintf(r->args, 4096, L"-u \"%s\" -b -e \"%s\" -C Dolphin.Core.EnableCheats=%s -C GFX.Settings.HiresTextures=%s", user,
               launch, out.n ? L"True" : L"False", s.textures ? L"True" : L"False");
    free(out.s);
    free(s.json_patches.s);
    free(s.codes.gecko.s); free(s.codes.gecko_on.s); free(s.codes.ar.s); free(s.codes.ar_on.s);
    free(s.codes.onframe.s); free(s.codes.onframe_on.s);
    if (g_dolphin_dry_run) { /* --test-dolphin-setup: the command, in Dolphin's folder, and nothing started */
        wchar_t file[MAX_PATH];
        path_join(file, user, L"RecompHub-command.txt");
        wchar_t* line = wdup_printf(L"\"%s\" %s\r\n", r->exe, r->args);
        char* u = to_utf8(line);
        write_file(file, u, (DWORD)strlen(u));
        free(u);
        free(line);
        free(r);
        return NULL;
    }
    InterlockedExchange(&g_dolphin_running, 1);
    HANDLE t = CreateThread(NULL, 0, dolphin_job, r, 0, NULL);
    if (!t) {
        InterlockedExchange(&g_dolphin_running, 0);
        free(r);
        return wdup_printf(L"Dolphin couldn't be started.");
    }
    CloseHandle(t);
    return NULL;
}
