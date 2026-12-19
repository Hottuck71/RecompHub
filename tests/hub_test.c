/* Checks Recomp Hub's pieces without its window: settings files, GitHub's release listing, unpacking layouts,
   running programs, and finding DolphinTool. Run with build.ps1 -Test. Needs the internet for the GitHub check. */
#define wWinMain hub_wWinMain
#include "hub.c"
#undef wWinMain

static int failures;
static int G_SPORTS, G_RESORT, G_PARTY, G_MP9, G_PLAY, G_MUSIC, G_VACATION; /* each game's place in GAMES, which is the home screen's order */
static int game_index(const wchar_t* repo) {
    for (int i = 0; i < NGAMES; i++)
        if (!wcscmp(GAMES[i].repo, repo)) return i;
    return -1;
}
#define CHECK(cond, ...) do { if (cond) { wprintf(L"  ok    "); } else { wprintf(L"  FAIL  "); failures++; } wprintf(__VA_ARGS__); wprintf(L"\n"); } while (0)

int wmain(void) {
    setvbuf(stdout, NULL, _IONBF, 0); /* a crash still shows how far the checks got */
    G_SPORTS = game_index(L"SportsRecomp");
    G_RESORT = game_index(L"ResortRecomp");
    G_PARTY = game_index(L"PartyRecomp");
    G_PLAY = game_index(L"PlayRecomp");
    G_MUSIC = game_index(L"MusicRecomp");
    G_VACATION = game_index(L"VacationRecomp");
    G_MP9 = game_index(L"Party9Recomp");
    wchar_t tmp[MAX_PATH], v[MAX_PATH];
    GetTempPathW(MAX_PATH, tmp);
    wcscat(tmp, L"recomphub-test");
    remove_tree(tmp);
    CreateDirectoryW(tmp, NULL);
    wcscpy(g_dir, tmp);
    path_join(g_ini, g_dir, L"RecompHub.ini");

    wprintf(L"settings\n");
    wchar_t ini[MAX_PATH];
    path_join(ini, tmp, L"launcher.ini");
    const char* seed = "dolphin_tool=C:\\x\\DolphinTool.exe\r\ngame=game\\DATA\r\ngfx_backend=3\r\n";
    write_file(ini, seed, (DWORD)strlen(seed));
    ini_set(ini, "relay", L"192.168.1.50");
    ini_set(ini, "dolphin_tool", L"D:\\Émulateurs\\DolphinTool.exe");
    ini_get(ini, "relay", v, MAX_PATH);
    CHECK(!wcscmp(v, L"192.168.1.50"), L"new key added: %s", v);
    ini_get(ini, "dolphin_tool", v, MAX_PATH);
    CHECK(!wcscmp(v, L"D:\\Émulateurs\\DolphinTool.exe"), L"key replaced, non-ASCII kept");
    ini_get(ini, "game", v, MAX_PATH);
    CHECK(!wcscmp(v, L"game\\DATA"), L"other keys untouched: %s", v);
    ini_get(ini, "gfx_backend", v, MAX_PATH);
    CHECK(!wcscmp(v, L"3"), L"last key untouched");
    CHECK(!ini_get(ini, "missing", v, MAX_PATH) && !v[0], L"missing key reads empty");
    char* raw = read_file(ini, NULL);
    CHECK(raw && !strstr(raw, "dolphin_tool=C:"), L"old value gone, one line per key");
    free(raw);
    write_file(ini, seed, (DWORD)strlen(seed));
    ini_set(ini, "game", L"game\\DATA"); /* the same value again: the file must not change at all */
    DWORD rl = 0;
    raw = read_file(ini, &rl);
    CHECK(raw && rl == strlen(seed) && !memcmp(raw, seed, rl), L"same value rewrites the file byte for byte (Windows line ends kept)");
    free(raw);
    ini_set(ini, "game", NULL);
    raw = read_file(ini, NULL);
    CHECK(raw && !strcmp(raw, "dolphin_tool=C:\\x\\DolphinTool.exe\r\ngfx_backend=3\r\n"), L"NULL removes the key and only that line");
    free(raw);
    wchar_t none[MAX_PATH];
    path_join(none, tmp, L"no-such.ini");
    CHECK(ini_set(none, "relay", NULL) && !file_exists(none), L"removing from a missing file creates nothing");

    wprintf(L"game folders\n");
    wchar_t d[MAX_PATH];
    game_dir(G_MP9, d);
    CHECK(wcsstr(d, L"\\Games\\Party9Recomp") != NULL, L"default folder: %s", d);
    CHECK(game_state(G_MP9) == NOT_INSTALLED, L"empty folder is not installed");
    path_join(v, g_dir, L"Games");
    CreateDirectoryW(v, NULL);
    CreateDirectoryW(d, NULL);
    wchar_t f[MAX_PATH];
    path_join(f, d, L"Launcher.exe");
    write_file(f, "x", 1);
    CHECK(game_state(G_MP9) == INSTALLED, L"Launcher.exe present = installed");
    path_join(f, d, L"Party9Recomp-Game.exe");
    write_file(f, "x", 1);
    CHECK(game_state(G_MP9) == BUILT, L"*-Game.exe present = built");
    CHECK(point_games_at(L"10.0.0.7") == 1, L"relay written to the one installed game");
    path_join(f, d, L"launcher.ini");
    ini_get(f, "relay", v, MAX_PATH);
    CHECK(!wcscmp(v, L"10.0.0.7"), L"game's launcher.ini has relay=%s", v);
    CHECK(hub_made_folder(G_MP9), L"the hub's own Games folder counts as installed by the hub");
    hub_set("dir_Party9Recomp", L"D:\\My own MP9");
    CHECK(!hub_made_folder(G_MP9), L"a folder the player chose doesn't (Uninstall then deletes nothing)");
    hub_set("dir_Party9Recomp", NULL);
    game_dir(G_MP9, v);
    CHECK(!wcscmp(v, d), L"forgetting the folder goes back to the default");

    wprintf(L"updates\n");
    CHECK(version_newer(L"0.2.0", L"0.1.0") && version_newer(L"v1.10.0", L"1.9.9") && version_newer(L"1.1", L"1.0.5"),
          L"newer versions compare as numbers, with or without v");
    CHECK(!version_newer(L"0.1.0", L"0.1.0") && !version_newer(L"1.0", L"1.0.0") && !version_newer(L"0.9.9", L"1.0.0"),
          L"the same or older isn't newer");
    wchar_t bd[MAX_PATH];
    path_join(bd, d, L"builder");
    CreateDirectoryW(bd, NULL);
    path_join(f, bd, L"version.txt");
    write_file(f, "\xEF\xBB\xBF" "0.1.0\r\n", 10);
    installed_version(G_MP9, v, 64);
    CHECK(!wcscmp(v, L"0.1.0"), L"installed version from builder\\version.txt: %s", v);
    path_join(f, d, L"game-build.txt");
    write_file(f, "0.1.0\nabc\nplain\n", 16);
    CHECK(!build_outdated(G_MP9), L"a build of the installed version isn't behind");
    wcscpy(g_latest[G_MP9], L"0.2.0");
    CHECK(update_available(G_MP9), L"0.2.0 on GitHub is an update for 0.1.0");
    path_join(f, bd, L"version.txt");
    write_file(f, "0.2.0", 5);
    CHECK(!update_available(G_MP9), L"after updating, no update is left");
    CHECK(build_outdated(G_MP9), L"the 0.1.0 build is behind the 0.2.0 files, so it's built again");
    BuildArgs ba;
    CHECK(!build_source(G_MP9, &ba), L"no disc to build from yet");
    wchar_t gd[MAX_PATH];
    _snwprintf(gd, MAX_PATH, L"%s\\game", d);
    CreateDirectoryW(gd, NULL);
    wcscat(gd, L"\\DATA");
    CreateDirectoryW(gd, NULL);
    wcscat(gd, L"\\sys");
    CreateDirectoryW(gd, NULL);
    path_join(f, gd, L"main.dol");
    write_file(f, "x", 1);
    CHECK(build_source(G_MP9, &ba) && wcsstr(ba.rom, L"\\game") && !ba.tool[0], L"the unpacked disc is built from again, no DolphinTool needed");
    g_latest[G_MP9][0] = 0;

    wprintf(L"unpacked release layouts\n");
    wchar_t u[MAX_PATH], sub[MAX_PATH], root[MAX_PATH];
    path_join(u, tmp, L"unpackA");
    CreateDirectoryW(u, NULL);
    path_join(sub, u, L"Party9Recomp");
    CreateDirectoryW(sub, NULL);
    path_join(f, sub, L"Launcher.exe");
    write_file(f, "x", 1);
    CHECK(release_root(u, root) && !wcscmp(root, sub), L"zip with a top folder");
    path_join(u, tmp, L"unpackB");
    CreateDirectoryW(u, NULL);
    path_join(f, u, L"Launcher.exe");
    write_file(f, "x", 1);
    CHECK(release_root(u, root) && !wcscmp(root, u), L"zip with files at the top");

    wprintf(L"GitHub releases\n");
    for (int i = 0; i < NGAMES; i++) {
        char* json = NULL;
        wchar_t api[256], url[2048], tag[64];
        _snwprintf(api, 256, L"https://api.github.com/repos/%s/releases/latest", GAMES[i].github);
        int st = http_get(api, L"application/vnd.github+json", NULL, &json, NULL);
        BOOL found = st == 200 && json && find_release_zip(json, url, tag);
        CHECK(found, L"%s %s -> %s", GAMES[i].repo, tag, found ? url : L"(none)");
        free(json);
    }
    char* body = NULL;
    int st = http_get(L"https://api.ipify.org", NULL, NULL, &body, NULL);
    CHECK(st == 200 && body && strchr(body, '.'), L"public address lookup answers");
    free(body);

    wprintf(L"programs and the network\n");
    char* out = NULL;
    int code = run_hidden(L"cmd.exe /c echo hello && exit 3", NULL, &out, 10000);
    CHECK(code == 3 && out && strstr(out, "hello"), L"run_hidden: exit code %d, output captured", code);
    free(out);
    code = run_hidden(L"cmd.exe /c ping -n 30 127.0.0.1 >nul", NULL, NULL, 1000);
    CHECK(code == -2, L"run_hidden stops a program past its time limit");
    code = run_powershell(L"Write-Output ('a'+'b'+\"c\")", &out, 30000);
    CHECK(code == 0 && out && strstr(out, "abc"), L"PowerShell via -EncodedCommand (quotes survive)");
    free(out);
    wchar_t ip[64] = L"";
    CHECK(local_ip(ip, 64), L"this PC's network address: %s", ip);
    CHECK(count_processes(L"explorer.exe", FALSE) > 0, L"process list works");
    wchar_t win[MAX_PATH];
    GetWindowsDirectoryW(win, MAX_PATH);
    CHECK(running_from(win), L"running_from sees programs in %s", win);
    CHECK(!running_from(tmp), L"running_from: nothing runs from an empty folder");

    wprintf(L"DolphinTool\n");
    wchar_t tool[MAX_PATH] = L"";
    BOOL t = find_dolphin_tool(tool);
    wprintf(L"  info  %s\n", t ? tool : L"not found on this PC (Browse would be needed)");

    wprintf(L"menu music\n");
    wchar_t md[MAX_PATH], f2[MAX_PATH];
    ensure_music_folder();
    music_dir(md);
    path_join(f2, md, L"Put menu music here.txt");
    CHECK(dir_exists(md) && file_exists(f2), L"the Music folder is made, with a note in it");
    /* half a second of a quiet tone, as a .wav: something to play */
    enum { RATE = 22050, SAMPLES = RATE / 2 };
    static unsigned char wav[44 + SAMPLES * 2];
    unsigned char* p = wav;
    #define PUT4(v) do { DWORD x_ = (v); memcpy(p, &x_, 4); p += 4; } while (0)
    #define PUT2(v) do { WORD x_ = (v); memcpy(p, &x_, 2); p += 2; } while (0)
    memcpy(p, "RIFF", 4); p += 4; PUT4(36 + SAMPLES * 2); memcpy(p, "WAVEfmt ", 8); p += 8;
    PUT4(16); PUT2(1); PUT2(1); PUT4(RATE); PUT4(RATE * 2); PUT2(2); PUT2(16);
    memcpy(p, "data", 4); p += 4; PUT4(SAMPLES * 2);
    for (int n = 0; n < SAMPLES; n++) PUT2((WORD)(short)(200 * sin(n * 0.06)));
    path_join(f2, md, L"b song.wav");
    write_file(f2, (const char*)wav, sizeof wav);
    path_join(f2, md, L"a song.mp3"); /* not a real mp3: it must be skipped, not stop the music */
    write_file(f2, "not music", 9);
    path_join(f2, md, L"cover.jpg");
    write_file(f2, "x", 1);
    wchar_t songs[8][MAX_PATH];
    int ns = list_music(md, songs, 8);
    CHECK(ns == 2 && wcsstr(songs[0], L"a song.mp3") && wcsstr(songs[1], L"b song.wav"), L"songs listed by name, other files left out (%d)", ns);
    g_wnd = CreateWindowW(L"STATIC", L"", 0, 0, 0, 0, 0, NULL, NULL, NULL, NULL); /* for "the song ended" messages */
    music_next();
    wchar_t mode[32] = L"";
    mciSendStringW(L"status " MUSIC_ALIAS L" mode", mode, 32, NULL);
    CHECK(g_music_open && g_song == 1 && !wcscmp(mode, L"playing"), L"a broken song is skipped and the next one plays (%s)", mode);
    music_pause();
    mciSendStringW(L"status " MUSIC_ALIAS L" mode", mode, 32, NULL);
    CHECK(!wcscmp(mode, L"paused"), L"pause (%s)", mode);
    music_resume();
    mciSendStringW(L"status " MUSIC_ALIAS L" mode", mode, 32, NULL);
    CHECK(!wcscmp(mode, L"playing"), L"and play on (%s)", mode);
    hub_set("music", L"0");
    CHECK(!music_on(), L"music off is remembered");
    hub_set("music", NULL);
    music_close();
    DestroyWindow(g_wnd);
    g_wnd = NULL;

    wprintf(L"home screen\n");
    CHECK(look_wii(), L"the Wii Menu look is the default");
    g_page = PAGE_HOME;
    layout_hits();
    {
        BOOL ch_ok = TRUE;
        for (int k = 0; k < ch_items(); k++) ch_ok &= hit_at(S(ch_x(k) + CH_W / 2), S(ch_y(k) + CH_H / 2)) == ch_item_id(k);
        CHECK(ch_ok && hit_at(S(ch_x(ch_items()) + CH_W / 2), S(ch_y(ch_items()) + CH_H / 2)) == -1 &&
              hit_at(S(POD_LX), S(POD_Y)) == HIT_OPTIONS && hit_at(S(POD_RX), S(POD_Y)) == HIT_MUSIC &&
              ch_y(CH_COLS * CH_ROWS - 1) + CH_H < BAR_TOP - 20 && ch_x(CH_COLS - 1) + CH_W <= CLIENT_W - 20,
              L"Wii look: a channel for each game and Play online, empty ones after, the two round buttons; all clear of the bar");
    }
    hub_set("look", L"classic"); /* the classic tiles, for the checks below */
    int last = tile_x(PER_PAGE - 1) + tile_w();
    CHECK(tile_x(0) >= 20 + ARROW_W && last <= CLIENT_W - 20 - ARROW_W, L"%d tiles fit across a page, between its arrows (%d..%d)", PER_PAGE, tile_x(0), last);
    CHECK(G_SPORTS == 0 && G_RESORT == 1 && G_PLAY == 2 && G_MUSIC == 3 && G_PARTY == 4 && G_MP9 == 5 && G_VACATION == 6 && HOME_PAGES == 3,
          L"page 1: Wii Sports, Wii Sports Resort, Wii Play; page 2: Wii Music, Wii Party, Mario Party 9; page 3: Go Vacation");
    CHECK(tile_x(G_VACATION) == (CLIENT_W - tile_w()) / 2, L"a page of one tile has it in the middle");
    g_page = PAGE_HOME;
    BOOL hits_ok = TRUE;
    for (int i = 0; i < NGAMES; i++) {
        g_home_page = page_of(i);
        layout_hits();
        hits_ok &= hit_at(S(tile_x(i) + tile_w() / 2), S(TILE_Y + tile_h() / 2)) == i;
    }
    g_home_page = 0;
    layout_hits();
    CHECK(hit_at(S(CLIENT_W - 14 - ARROW_W / 2), S(arrow_y() + ARROW_H / 2)) == HIT_NEXT && hit_at(S(14 + ARROW_W / 2), S(arrow_y() + ARROW_H / 2)) == -1,
          L"page 1 has a next-page arrow and no previous one");
    g_home_page = HOME_PAGES - 1;
    layout_hits();
    CHECK(hit_at(S(14 + ARROW_W / 2), S(arrow_y() + ARROW_H / 2)) == HIT_PREV && hit_at(S(CLIENT_W - 14 - ARROW_W / 2), S(arrow_y() + ARROW_H / 2)) == -1 &&
          hit_at(S(tile_x(G_VACATION) + tile_w() / 2), S(TILE_Y + tile_h() / 2)) == G_VACATION && hit_at(S(dot_x(0) + 7), S(DOTS_Y + 7)) == HIT_DOT0,
          L"last page: back arrow, Go Vacation's tile, a dot per page");
    g_home_page = 0;
    layout_hits();
    CHECK(TILE_Y + tile_h() + 34 < ONLINE_Y, L"the line under each tile clears the Play online button");
    CHECK(hits_ok && hit_at(S(CLIENT_W / 2), S(ONLINE_Y + ONLINE_H / 2)) == HIT_ONLINE && hit_at(S(5), S(5)) == -1,
          L"clicking a tile opens that game; Play online; nothing in a corner");
    hub_set("look", NULL);
    CHECK(sd_round_box(0, 0, 50, 30, 10) < 0 && sd_round_box(49.9f, 29.9f, 50, 30, 10) > 0 && fabsf(sd_round_box(50, 0, 50, 30, 10)) < .01f,
          L"rounded box edges");
    CHECK(sd_star5(0, 0, 10, .5f) < 0 && sd_star5(0, -9.9f, 10, .5f) < 0 && sd_star5(9, 9, 10, .5f) > 0, L"star: inside, its top point, outside");
    Canvas cv = {64, 48, calloc(64 * 48, 4)};
    draw_stripes(&cv);
    uint32_t mid_px = cv.px[24 * 64 + 32] & 255, top_px = cv.px[64 + 32] & 255;
    draw_tile(&cv, 8, 6, 48, 36, 8, G_RESORT, 0.f, -2.f, 1.f); /* Wii Sports Resort, with no picture: drawn sky */
    uint32_t sky = cv.px[14 * 64 + 32];
    CHECK(mid_px > top_px && (sky & 255) > ((sky >> 16) & 255), L"background brightest in the middle; the Resort tile is sky blue");
    draw_stripes(&cv);
    draw_tile(&cv, 8, 6, 48, 36, 8, G_RESORT, 0.f, -2.f, 0.f);
    uint32_t bare = cv.px[14 * 64 + 32];
    draw_stripes(&cv);
    CHECK(bare == cv.px[14 * 64 + 32], L"a tile that hasn't faded in yet draws nothing");
    draw_tile(&cv, 8, 6, 48, 36, 8, G_RESORT, 1.f, -2.f, 1.f);
    uint32_t plain = cv.px[24 * 64 + 32];
    draw_stripes(&cv);
    draw_tile(&cv, 8, 6, 48, 36, 8, G_RESORT, 1.f, .6f, 1.f); /* the sweep's band through the middle */
    uint32_t swept = cv.px[24 * 64 + 32];
    CHECK(((swept >> 16) & 255) > ((plain >> 16) & 255) + 30, L"the light sweep brightens the tile where it passes");
    free(cv.px);
    CHECK(ease_out_cubic(0) == 0.f && fabsf(ease_out_cubic(1) - 1.f) < 1e-6f && ease_out_back(.7f) > 1.f && fabsf(ease_out_back(1) - 1.f) < 1e-5f,
          L"easing: starts at 0, ends at 1, the drop-in overshoots a little");

    wprintf(L"tile pictures\n");
    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    CHECK(picture_matches(G_RESORT, L"resort.jpg") && picture_matches(G_RESORT, L"Wii Sports Resort.png") && picture_matches(G_RESORT, L"ResortRecomp.jpg") &&
          picture_matches(G_PARTY, L"party.jpg") && picture_matches(G_PARTY, L"Wii Party.jpeg") && picture_matches(G_MP9, L"marioparty9.jpg") &&
          picture_matches(G_MP9, L"Mario Party 9.png") && picture_matches(G_MP9, L"party9.jpg"),
          L"pictures match by game name, with or without Wii / Recomp");
    CHECK(!picture_matches(G_PARTY, L"marioparty9.jpg") && !picture_matches(G_MP9, L"party.jpg") && !picture_matches(G_RESORT, L"party.jpg") && !picture_matches(G_RESORT, L".jpg"),
          L"and not another game's");
    ensure_art_folder();
    wchar_t ad[MAX_PATH], bmp[MAX_PATH];
    art_dir(ad);
    path_join(f2, ad, L"Put tile pictures here.txt");
    CHECK(dir_exists(ad) && file_exists(f2), L"the Tile art folder is made, with a note in it");
    /* an 8 x 6 picture: red on the left half, blue on the right, as a .bmp */
    static unsigned char bm[54 + 8 * 6 * 4];
    memset(bm, 0, sizeof bm);
    p = bm;
    memcpy(p, "BM", 2); p += 2; PUT4(sizeof bm); PUT4(0); PUT4(54);
    PUT4(40); PUT4(8); PUT4(6); PUT2(1); PUT2(32); PUT4(0); PUT4(8 * 6 * 4); PUT4(2835); PUT4(2835); PUT4(0); PUT4(0);
    for (int y = 0; y < 6; y++)
        for (int x = 0; x < 8; x++) { *p++ = x < 4 ? 0 : 255; *p++ = 0; *p++ = x < 4 ? 255 : 0; *p++ = 255; }
    path_join(bmp, ad, L"Wii Party.bmp");
    write_file(bmp, (const char*)bm, sizeof bm);
    BOOL changed = load_tile_pictures();
    CHECK(changed && g_pic[G_PARTY].px && g_pic[G_PARTY].w == 8 && g_pic[G_PARTY].h == 6 && !g_pic[G_RESORT].px && !g_pic[G_MP9].px, L"Wii Party.bmp read for Wii Party only");
    Col left = picture_at(&g_pic[G_PARTY], .1f, .5f, 8.f / 6, 120.f), right = picture_at(&g_pic[G_PARTY], .9f, .5f, 8.f / 6, 120.f);
    CHECK(left.r > 200 && left.b < 50 && right.b > 200 && right.r < 50, L"its colours come through (red left, blue right)");
    CHECK(!load_tile_pictures(), L"reading again with nothing new changes nothing");
    DeleteFileW(bmp);
    CHECK(load_tile_pictures() && !g_pic[G_PARTY].px, L"taking the picture away goes back to the drawn tile");
    path_join(bmp, ad, L"Mario Party 9.png");
    write_file(bmp, "not a picture", 13);
    load_tile_pictures();
    CHECK(!g_pic[G_MP9].px, L"a broken picture is ignored");
    DeleteFileW(bmp);

    wprintf(L"box art\n");
    CHECK(!wcscmp(game_id(G_RESORT), L"RZTE01") && !wcscmp(game_id(G_PARTY), L"SUPE01") && !wcscmp(game_id(G_MP9), L"SSQE01"), L"each recomp's disc ID");
    wchar_t cov[MAX_PATH], cdir[MAX_PATH];
    cover_path(G_PARTY, cov);
    CHECK(wcsstr(cov, L"\\Tile art\\Covers\\SUPE01.png") != NULL, L"covers go in Tile art\\Covers, named by disc ID");
    wcscpy(cdir, cov);
    *wcsrchr(cdir, L'\\') = 0;
    CreateDirectoryW(cdir, NULL);
    /* a tall 6 x 12 green "cover" */
    static unsigned char tb[54 + 6 * 12 * 4];
    memset(tb, 0, sizeof tb);
    p = tb;
    memcpy(p, "BM", 2); p += 2; PUT4(sizeof tb); PUT4(0); PUT4(54);
    PUT4(40); PUT4(6); PUT4(12); PUT2(1); PUT2(32); PUT4(0); PUT4(6 * 12 * 4); PUT4(2835); PUT4(2835); PUT4(0); PUT4(0);
    for (int n = 0; n < 6 * 12; n++) { *p++ = 40; *p++ = 220; *p++ = 40; *p++ = 255; }
    write_file(cov, (const char*)tb, sizeof tb);
    load_tile_pictures();
    CHECK(g_pic[G_PARTY].px && g_pic[G_PARTY].h == 12 && !g_pic_own[G_PARTY], L"with no picture of yours, a game shows its cover");
    Col mid = picture_at(&g_pic[G_PARTY], .5f, .5f, 4.f / 3, 180.f), side = picture_at(&g_pic[G_PARTY], .03f, .5f, 4.f / 3, 180.f);
    CHECK(mid.g > 200 && side.g < mid.g - 40 && side.g > side.r, L"a tall cover is whole in the middle, a dimmed blur of it at the sides (green %d, %d)", (int)mid.g, (int)side.g);
    path_join(bmp, ad, L"party.jpg"); /* a .bmp named .jpg: Windows reads it by what it is */
    write_file(bmp, (const char*)bm, sizeof bm);
    load_tile_pictures();
    CHECK(g_pic[G_PARTY].w == 8 && g_pic_own[G_PARTY], L"your own picture wins over the cover");
    DeleteFileW(bmp);
    DeleteFileW(cov);
    load_tile_pictures();
    memset(g_cover_tried, 0, sizeof g_cover_tried);
    if (_wgetenv(L"RECOMPHUB_TEST_NO_COVERS")) { /* GameTDB is down now and then, and each try waits a minute */
        wprintf(L"  SKIPPED  downloading covers from GameTDB\n");
    } else {
    int got = fetch_covers_now();
    BOOL all_png = TRUE;
    for (int i = 0; i < NGAMES; i++) { cover_path(i, cov); all_png &= is_png(cov); }
    load_tile_pictures();
    CHECK(got == NGAMES && all_png && g_pic[G_RESORT].px && g_pic[G_PARTY].px && g_pic[G_MP9].px && g_pic[G_RESORT].h > g_pic[G_RESORT].w,
          L"GameTDB: %d covers downloaded and shown (%d x %d)", got, g_pic[G_RESORT].w, g_pic[G_RESORT].h);
    memset(g_cover_tried, 0, sizeof g_cover_tried);
    CHECK(fetch_covers_now() == 0, L"covers already there aren't downloaded again");
    }

    wprintf(L"click chime\n");
    make_click();
    DWORD dlen = 0;
    if (g_click_wav) memcpy(&dlen, g_click_wav + 40, 4);
    CHECK(g_click_wav && !memcmp(g_click_wav, "RIFF", 4) && !memcmp(g_click_wav + 8, "WAVEfmt ", 8) && dlen == CLICK_SAMPLES * 2 &&
          g_click_len == 44 + dlen, L"a .wav made in memory (%lu ms)", (unsigned long)(CLICK_SAMPLES * 1000 / CLICK_RATE));
    const short* pcm = (const short*)(g_click_wav + 44);
    int peak = 0, peak_at = 0, late = 0;
    float second = 0, before = 0;
    for (int n = 0; n < CLICK_SAMPLES; n++) {
        int a = abs(pcm[n]);
        if (a > peak) { peak = a; peak_at = n; }
        if (n > CLICK_SAMPLES - CLICK_RATE / 200 && a > late) late = a; /* the last 5 ms */
    }
    for (int n = CLICK_RATE * 40 / 1000; n < CLICK_RATE * 50 / 1000; n++) before += fabsf(pcm[n]);
    for (int n = CLICK_RATE * 60 / 1000; n < CLICK_RATE * 70 / 1000; n++) second += fabsf(pcm[n]);
    CHECK(peak > 6000 && peak < 32000 && peak_at < CLICK_RATE / 20, L"loud enough, never clipped, peaking at the start (%d at %d ms)", peak, peak_at * 1000 / CLICK_RATE);
    CHECK(second > before * 1.2f, L"the second note comes in at 55 ms");
    CHECK(late < 300, L"it ends in silence (no click at the end)");
    CHECK(PlaySoundW((LPCWSTR)g_click_wav, NULL, SND_MEMORY | SND_SYNC | SND_NODEFAULT), L"Windows plays it");

    wprintf(L"full screen (a window that's never shown)\n");
    hub_set("auto_update", L"0");
    hub_set("music", L"0");
    g_inst = GetModuleHandleW(NULL);
    g_white = CreateSolidBrush(RGB(255, 255, 255));
    INITCOMMONCONTROLSEX icc = {sizeof icc, ICC_STANDARD_CLASSES | ICC_PROGRESS_CLASS | ICC_LISTVIEW_CLASSES};
    InitCommonControlsEx(&icc);
    make_fonts();
    WNDCLASSW wc = {0};
    wc.lpfnWndProc = wnd_proc;
    wc.hInstance = g_inst;
    wc.lpszClassName = L"RecompHubTest";
    RegisterClassW(&wc);
    RECT r0 = {0, 0, S(CLIENT_W), S(CLIENT_H)}, r, c;
    AdjustWindowRect(&r0, WINDOW_STYLE, FALSE);
    CreateWindowW(L"RecompHubTest", L"", WINDOW_STYLE, 120, 90, r0.right - r0.left, r0.bottom - r0.top, NULL, NULL, g_inst, NULL);
    GetWindowRect(g_wnd, &r0);
    MONITORINFO mi = {sizeof mi};
    GetMonitorInfoW(MonitorFromWindow(g_wnd, MONITOR_DEFAULTTONEAREST), &mi);
    g_page = PAGE_HOME;
    SetWindowTextW(ctl(ID_JOIN), L"typed.example");
    LVITEMW row = {LVIF_TEXT, 0};
    row.pszText = L"A mod";
    g_filling_mods = TRUE;
    ListView_InsertItem(ctl(ID_MLIST), &row);
    ListView_SetCheckState(ctl(ID_MLIST), 0, TRUE);
    RECT row0, row1, row2;
    ListView_GetItemRect(ctl(ID_MLIST), 0, &row0, LVIR_BOUNDS);
    MSG f11 = {g_wnd, WM_KEYDOWN, VK_F11, 0}, held = {g_wnd, WM_KEYDOWN, VK_F11, 1 << 30}, esc = {g_wnd, WM_KEYDOWN, VK_ESCAPE, 0}, alt_enter = {g_wnd, WM_SYSKEYDOWN, VK_RETURN, 1 << 29};
    CHECK(!full_key(&esc) && !g_full, L"Esc does nothing to a window");
    CHECK(full_key(&f11) && g_full && GetWindowRect(g_wnd, &r) && EqualRect(&r, &mi.rcMonitor), L"F11 fills the screen (%ld x %ld)", r.right - r.left, r.bottom - r.top);
    GetClientRect(g_wnd, &c);
    CHECK(EqualRect(&c, &(RECT){0, 0, r.right - r.left, r.bottom - r.top}), L"no title bar or border");
    CHECK(S(CLIENT_W) + 2 * g_ox <= c.right + 1 && S(CLIENT_H) + 2 * g_oy <= c.bottom + 1 && (g_ox <= 10 * g_dpi / 96 || g_oy <= 10 * g_dpi / 96), L"the layout fits, and fills it one way (%d%%, %d and %d to spare)", g_dpi * 100 / 96, g_ox, g_oy);
    CHECK(full_key(&held) && g_full, L"holding F11 down doesn't flicker back");
    int bx, by, br;
    mini_button(HIT_QUIT, &bx, &by, &br);
    CHECK(hit_at(g_ox + S(bx), g_oy + S(by)) == HIT_QUIT && hit_at(g_ox + S(POD_LX), g_oy + S(POD_Y)) == HIT_OPTIONS, L"the buttons are where they're drawn");
    ListView_GetItemRect(ctl(ID_MLIST), 0, &row1, LVIR_BOUNDS);
    RECT q;
    GetWindowRect(ctl(ID_PLAY), &q);
    CHECK(q.right - q.left == S(190) && q.left - r.left == g_ox + S(CARD_X + 30), L"the pages' buttons grew with it");
    hub_get("fullscreen", v, 8);
    CHECK(!wcscmp(v, L"1"), L"remembered");
    g_page = PAGE_OPTIONS;
    CHECK(!full_key(&esc) && g_full, L"Esc on a page is Back, not this");
    g_page = PAGE_HOME;
    CHECK(full_key(&esc) && !g_full && GetWindowRect(g_wnd, &r) && EqualRect(&r, &r0), L"Esc at home: the same window in the same place");
    hub_get("fullscreen", v, 8);
    GetWindowTextW(ctl(ID_JOIN), v + 10, 64);
    CHECK(!v[0] && !wcscmp(v + 10, L"typed.example") && g_dpi == g_base_dpi && !g_ox && !g_oy, L"settings, typed text and sizes as before");
    ListView_GetItemRect(ctl(ID_MLIST), 0, &row2, LVIR_BOUNDS);
    CHECK(row1.bottom - row1.top > row0.bottom - row0.top && row2.bottom - row2.top <= row0.bottom - row0.top + 2 && ListView_GetCheckState(ctl(ID_MLIST), 0),
          L"the mod list's rows grow and shrink again, ticks kept (%ld, %ld, %ld)", row0.bottom - row0.top, row1.bottom - row1.top, row2.bottom - row2.top);
    SendMessageW(g_wnd, WM_SYSCOMMAND, SC_MAXIMIZE, 0);
    CHECK(g_full, L"the maximize button does it too");
    CHECK(full_key(&alt_enter) && !g_full, L"and Alt+Enter");
    mini_button(HIT_QUIT, &bx, &by, &br);
    CHECK(hit_at(S(bx), S(by)) == -1, L"the Close button is only there in full screen");
    DWORD gdi = GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS);
    for (int k = 0; k < 40; k++) set_full(!g_full);
    DWORD gdi2 = GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS);
    CHECK(gdi2 <= gdi + 8, L"going back and forth 40 times leaks nothing (%lu, then %lu drawing objects)", gdi, gdi2);
    DestroyWindow(g_wnd);
    g_wnd = NULL;

    remove_tree(tmp);
    wprintf(failures ? L"\n%d FAILED\n" : L"\nall passed\n", failures);
    return failures != 0;
}
