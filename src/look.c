/* Recomp Hub's look and sound: the striped home screen with a glossy tile per game (the player's own picture from
   the Tile art folder, box art, or drawn art), its animations and click chime, the Back button and the white card
   the game pages sit on, and menu music from the Music folder. Included by hub.c (it uses its globals).

   Shapes are drawn pixel by pixel into a 32-bit bitmap from distance functions, which gives smooth edges without
   GDI+; text goes on top with ordinary GDI. All sizes are in 96-DPI units, scaled with S(). */

/* ================= drawing ================= */
/* 0x00RRGGBB, top row first. ox, oy: where the 880 x 528 layout's corner is, so a wider or taller screen has room
   around it; everything but the stripes draws from there. */
typedef struct { int w, h; uint32_t* px; int ox, oy; } Canvas;
typedef struct { float r, g, b; } Col;

static Col rgb(float r, float g, float b) { Col c = {r, g, b}; return c; }
static const Col WHITE = {255, 255, 255}, BLACK = {0, 0, 0};
static float clampf(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }
static float smooth(float e0, float e1, float x) { float t = clampf((x - e0) / (e1 - e0), 0.f, 1.f); return t * t * (3.f - 2.f * t); }
static Col mixc(Col a, Col b, float t) { t = clampf(t, 0.f, 1.f); return rgb(a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t); }
static float fs(float x) { return x * g_dpi / 96.f; } /* a scaled size, keeping fractions */
/* Runs fn over the rows y0..y1 in bands, one per processor core: full screen has many times the window's pixels. */
typedef void (*RowFn)(const void* a, int y0, int y1);
static struct { RowFn fn; const void* a; int y0, y1, bands; volatile LONG next; } g_par;
static void par_take(void) {
    int b;
    while ((b = InterlockedIncrement(&g_par.next) - 1) < g_par.bands) {
        int n = g_par.y1 - g_par.y0;
        g_par.fn(g_par.a, g_par.y0 + (int)((LONGLONG)n * b / g_par.bands), g_par.y0 + (int)((LONGLONG)n * (b + 1) / g_par.bands));
    }
}
static VOID CALLBACK par_work(PTP_CALLBACK_INSTANCE i, PVOID ctx, PTP_WORK w) { (void)i; (void)ctx; (void)w; par_take(); }
static void par_rows(RowFn fn, const void* a, int y0, int y1) { /* only the window's thread draws, so one job at a time */
    static PTP_WORK work;
    static int cores;
    if (!cores) {
        SYSTEM_INFO si;
        GetSystemInfo(&si);
        cores = si.dwNumberOfProcessors > 12 ? 12 : (int)si.dwNumberOfProcessors;
        work = CreateThreadpoolWork(par_work, NULL, NULL);
    }
    if (y1 <= y0) return;
    if (!work || cores < 2 || y1 - y0 < 48) { fn(a, y0, y1); return; }
    g_par.fn = fn; g_par.a = a; g_par.y0 = y0; g_par.y1 = y1; g_par.bands = cores * 2; g_par.next = 0;
    for (int i = 1; i < cores; i++) SubmitThreadpoolWork(work);
    par_take();
    WaitForThreadpoolWorkCallbacks(work, FALSE);
}
static double g_anim_t;   /* seconds, for things that move on their own */
static float g_ring_phase; /* the online tile's rings, moving out while it's picked */

/* Blends colour k over the pixel at (x, y) by a (0..1). */
static void put(Canvas* c, int x, int y, Col k, float a) {
    x += c->ox;
    y += c->oy;
    if (a <= 0.f || x < 0 || y < 0 || x >= c->w || y >= c->h) return;
    if (a > 1.f) a = 1.f;
    uint32_t* p = &c->px[y * c->w + x];
    float r = (float)((*p >> 16) & 255), g = (float)((*p >> 8) & 255), b = (float)(*p & 255);
    r += (clampf(k.r, 0, 255) - r) * a;
    g += (clampf(k.g, 0, 255) - g) * a;
    b += (clampf(k.b, 0, 255) - b) * a;
    *p = ((uint32_t)(r + .5f) << 16) | ((uint32_t)(g + .5f) << 8) | (uint32_t)(b + .5f);
}
/* Signed distance from a point (relative to the centre) to a rounded box: negative inside. */
static float sd_round_box(float px, float py, float hw, float hh, float r) {
    float qx = fabsf(px) - hw + r, qy = fabsf(py) - hh + r;
    float ox = fmaxf(qx, 0.f), oy = fmaxf(qy, 0.f);
    return sqrtf(ox * ox + oy * oy) + fminf(fmaxf(qx, qy), 0.f) - r;
}
/* A five-pointed star of outer radius r, point up (after Inigo Quilez's sdStar5). */
static float sd_star5(float px, float py, float r, float rf) {
    const float k1x = 0.809016994f, k1y = -0.587785252f, k2x = -k1x, k2y = k1y;
    py = -py; /* screen y runs down */
    px = fabsf(px);
    float d = fmaxf(k1x * px + k1y * py, 0.f);
    px -= 2.f * d * k1x; py -= 2.f * d * k1y;
    d = fmaxf(k2x * px + k2y * py, 0.f);
    px -= 2.f * d * k2x; py -= 2.f * d * k2y;
    px = fabsf(px);
    py -= r;
    float bax = rf * -k1y, bay = rf * k1x - 1.f;
    float h = clampf((px * bax + py * bay) / (bax * bax + bay * bay), 0.f, r);
    float dx = px - bax * h, dy = py - bay * h;
    float s = py * bax - px * bay;
    return sqrtf(dx * dx + dy * dy) * (s < 0 ? -1.f : 1.f);
}
/* Distance to the segment a-b, minus a radius: a rounded line. */
static float sd_capsule(float px, float py, float ax, float ay, float bx, float by, float r) {
    float pax = px - ax, pay = py - ay, bax = bx - ax, bay = by - ay;
    float h = clampf((pax * bax + pay * bay) / (bax * bax + bay * bay), 0.f, 1.f);
    float dx = pax - bax * h, dy = pay - bay * h;
    return sqrtf(dx * dx + dy * dy) - r;
}
static void fill_capsule(Canvas* c, float ax, float ay, float bx, float by, float r, Col k) {
    int x0 = (int)fminf(ax, bx) - (int)r - 2, x1 = (int)fmaxf(ax, bx) + (int)r + 2;
    int y0 = (int)fminf(ay, by) - (int)r - 2, y1 = (int)fmaxf(ay, by) + (int)r + 2;
    for (int y = y0; y <= y1; y++)
        for (int x = x0; x <= x1; x++) put(c, x, y, k, clampf(.5f - sd_capsule(x + .5f, y + .5f, ax, ay, bx, by, r), 0, 1));
}
/* A filled triangle, smoothed by sampling each pixel 4x4. */
static void fill_triangle(Canvas* c, float ax, float ay, float bx, float by, float cx, float cy, Col k) {
    int x0 = (int)fminf(ax, fminf(bx, cx)) - 1, x1 = (int)fmaxf(ax, fmaxf(bx, cx)) + 1;
    int y0 = (int)fminf(ay, fminf(by, cy)) - 1, y1 = (int)fmaxf(ay, fmaxf(by, cy)) + 1;
    float area = (bx - ax) * (cy - ay) - (by - ay) * (cx - ax);
    for (int y = y0; y <= y1; y++)
        for (int x = x0; x <= x1; x++) {
            int in = 0;
            for (int sy = 0; sy < 4; sy++)
                for (int sx = 0; sx < 4; sx++) {
                    float px = x + (sx + .5f) / 4.f, py = y + (sy + .5f) / 4.f;
                    float w0 = (bx - px) * (cy - py) - (by - py) * (cx - px);
                    float w1 = (cx - px) * (ay - py) - (cy - py) * (ax - px);
                    float w2 = (ax - px) * (by - py) - (ay - py) * (bx - px);
                    if (area > 0 ? (w0 >= 0 && w1 >= 0 && w2 >= 0) : (w0 <= 0 && w1 <= 0 && w2 <= 0)) in++;
                }
            put(c, x, y, k, in / 16.f);
        }
}

/* The background: light grey with fine horizontal lines, whitest across the middle. */
static void stripe_rows(const void* a, int y0, int y1) {
    const Canvas* c = a;
    int period = S(4) < 3 ? 3 : S(4);
    for (int y = y0; y < y1; y++) {
        float v = (y + .5f) / c->h, mid = 1.f - 4.f * (v - .5f) * (v - .5f);
        float row = 214.f + 36.f * mid - ((y % period) == 0 ? 7.f : 0.f);
        for (int x = 0; x < c->w; x++) {
            float u = (x + .5f) / c->w, glow = 9.f * expf(-((u - .5f) / .38f) * ((u - .5f) / .38f)) * mid;
            float l = fminf(row + glow, 255.f);
            uint32_t g = (uint32_t)l, b = (uint32_t)fminf(l + 2.f, 255.f);
            c->px[y * c->w + x] = (g << 16) | (g << 8) | b;
        }
    }
}
static void draw_stripes(Canvas* c) { par_rows(stripe_rows, c, 0, c->h); }

/* ---- tile pictures: drawn from shapes, one look per game ---- */
enum { ART_RESORT, ART_PARTY, ART_MP9, ART_ONLINE, ART_OTHER, ART_SPORTS, ART_PLAY, ART_MUSIC, ART_VACATION };
static int game_art(int i) {
    if (!wcscmp(GAMES[i].repo, L"ResortRecomp")) return ART_RESORT;
    if (!wcscmp(GAMES[i].repo, L"PartyRecomp")) return ART_PARTY;
    if (!wcscmp(GAMES[i].repo, L"Party9Recomp")) return ART_MP9;
    if (!wcscmp(GAMES[i].repo, L"SportsRecomp")) return ART_SPORTS;
    if (!wcscmp(GAMES[i].repo, L"PlayRecomp")) return ART_PLAY;
    if (!wcscmp(GAMES[i].repo, L"MusicRecomp")) return ART_MUSIC;
    if (!wcscmp(GAMES[i].repo, L"VacationRecomp")) return ART_VACATION;
    return ART_OTHER;
}
static COLORREF art_shadow(int art) { /* the colour under a tile's white title */
    static const COLORREF k[] = {RGB(16, 48, 132), RGB(196, 78, 0), RGB(112, 0, 14), RGB(0, 92, 62), RGB(30, 34, 96),
                                 RGB(20, 96, 40), RGB(176, 84, 0), RGB(92, 20, 24), RGB(0, 84, 140)};
    return k[art];
}
static uint32_t hash32(uint32_t x) { x ^= x >> 16; x *= 0x7feb352d; x ^= x >> 15; x *= 0x846ca68b; x ^= x >> 16; return x; }
static float rnd(uint32_t seed) { return (hash32(seed) & 0xFFFFFF) / 16777216.f; }

/* The colour at (u, v) in 0..1 across the picture; aspect = width / height, pix = one pixel in v units. */
static Col art_at(int art, float u, float v, float aspect, float pix) {
    Col k;
    float ux = u * aspect;
    switch (art) {
    case ART_RESORT: { /* sky, clouds low down, and the sun's flare top left */
        Col top = rgb(22, 62, 176), mid = rgb(64, 136, 226), bot = rgb(226, 240, 253);
        k = v < .55f ? mixc(top, mid, v / .55f) : mixc(mid, bot, (v - .55f) / .45f);
        static const float cl[][4] = {{.12f, .80f, .30f, .10f}, {.46f, .86f, .36f, .11f}, {.84f, .78f, .30f, .10f},
                                      {.30f, .69f, .20f, .07f}, {.68f, .66f, .24f, .07f}, {.55f, 1.0f, .55f, .12f},
                                      {.02f, .98f, .30f, .10f}, {.98f, .95f, .30f, .10f}, {.62f, .40f, .26f, .03f},
                                      {.22f, .30f, .18f, .025f}};
        float cloud = 0;
        for (size_t n = 0; n < sizeof cl / sizeof *cl; n++) {
            float dx = (u - cl[n][0]) / cl[n][2], dy = (v - cl[n][1]) / cl[n][3];
            cloud = fmaxf(cloud, 1.f - smooth(.55f, 1.f, sqrtf(dx * dx + dy * dy)));
        }
        k = mixc(k, WHITE, cloud * .93f);
        float sx = (u - .1f) * aspect, sy = v - .07f, d2 = sx * sx + sy * sy;
        float sun = expf(-d2 * 70.f) * .95f + expf(-d2 * 7.f) * .22f;
        float ca = .906f, sa = .423f; /* a streak at 25 degrees */
        float along = ca * sx + sa * sy, perp = -sa * sx + ca * sy;
        float streak = along > 0 ? expf(-perp * perp * 2500.f) * expf(-along * 2.4f) * .75f : 0.f;
        k = mixc(k, WHITE, sun + streak);
        break;
    }
    case ART_PARTY: { /* warm orange with confetti */
        k = mixc(rgb(255, 204, 46), rgb(255, 118, 22), v);
        float gx = (u - .5f) * aspect, gy = v - .5f;
        k = mixc(k, rgb(255, 242, 176), .38f * expf(-(gx * gx + gy * gy) * 5.f));
        static const Col conf[] = {{255, 255, 255}, {238, 62, 128}, {38, 178, 245}, {96, 190, 98}, {168, 72, 190}};
        for (uint32_t n = 0; n < 30; n++) {
            float cx = rnd(n * 4 + 1), cy = rnd(n * 4 + 2), r = .016f + .024f * rnd(n * 4 + 3);
            if (fabsf(cy - .5f) < .22f && fabsf(cx - .5f) < .47f) continue; /* keep the title clear */
            float dx = (u - cx) * aspect, dy = v - cy;
            float d = sqrtf(dx * dx + dy * dy) - r;
            k = mixc(k, conf[hash32(n * 4 + 4) % 5], clampf(.5f - d / pix, 0, 1) * .9f);
        }
        break;
    }
    case ART_MP9: { /* red with a soft sunburst and gold stars */
        k = mixc(rgb(234, 46, 54), rgb(146, 12, 28), v);
        float ax = (u - .5f) * aspect, ay = v - .52f;
        float ang = atan2f(ay, ax);
        k = mixc(k, WHITE, (sinf(ang * 12.f) > 0 ? .07f : 0.f) * (1.f - smooth(.1f, 1.1f, sqrtf(ax * ax + ay * ay))));
        static const float st[][3] = {{.17f, .17f, .085f}, {.84f, .13f, .06f}, {.86f, .85f, .10f}, {.14f, .84f, .065f}, {.52f, .07f, .04f}};
        for (size_t n = 0; n < sizeof st / sizeof *st; n++) {
            float d = sd_star5((u - st[n][0]) * aspect, v - st[n][1], st[n][2], .48f);
            k = mixc(k, rgb(150, 70, 0), clampf(.5f - (d - pix * 1.5f) / pix, 0, 1)); /* a darker rim */
            k = mixc(k, mixc(rgb(255, 236, 120), rgb(255, 190, 30), (v - st[n][1]) / st[n][2] * .5f + .5f), clampf(.5f - d / pix, 0, 1));
        }
        break;
    }
    case ART_SPORTS: { /* a tennis court seen from the baseline under a pale sky, and a ball in the air */
        float horizon = .46f;
        if (v < horizon) {
            k = mixc(rgb(120, 186, 246), rgb(222, 240, 255), v / horizon);
        } else {
            float t = (v - horizon) / (1.f - horizon); /* 0 at the far end, 1 at the near */
            k = mixc(rgb(64, 154, 74), rgb(34, 120, 52), t);
            float depth = .08f + .92f * t;                    /* the court narrows into the distance */
            float cx = (u - .5f) * aspect / depth;            /* across the court, in near-end units */
            float line = pix * 1.4f / depth;
            float sides[] = {-.62f, -.46f, 0.f, .46f, .62f};  /* doubles and singles sidelines, the centre line */
            for (size_t n = 0; n < sizeof sides / sizeof *sides; n++) {
                if (n == 2 && t < .42f) continue;              /* the centre line starts at the service line */
                k = mixc(k, WHITE, clampf(.5f - (fabsf(cx - sides[n]) - line) / (pix / depth), 0, 1) * .92f);
            }
            float rows[] = {.02f, .42f};                      /* the far baseline and the service line */
            for (size_t n = 0; n < 2; n++)
                if (fabsf(cx) < .62f) k = mixc(k, WHITE, clampf(.5f - (fabsf(t - rows[n]) - pix) / pix, 0, 1) * .92f);
        }
        float bx = (u - .76f) * aspect, by = v - .26f, r = .13f; /* the ball, with its seam */
        float d = sqrtf(bx * bx + by * by);
        if (d < r + pix) {
            Col ball = mixc(rgb(236, 248, 92), rgb(170, 196, 30), clampf((bx + by) / (2.f * r) + .5f, 0, 1));
            float seam = fabsf(sqrtf((bx - r * .95f) * (bx - r * .95f) + by * by) - r * .78f);
            float seam2 = fabsf(sqrtf((bx + r * .95f) * (bx + r * .95f) + by * by) - r * .78f);
            ball = mixc(ball, WHITE, clampf(.5f - (fminf(seam, seam2) - pix * 1.2f) / pix, 0, 1) * .95f);
            k = mixc(k, ball, clampf(.5f - (d - r) / pix, 0, 1));
        }
        float sx = (u - .76f) * aspect, sy = v - .62f; /* its shadow on the court */
        k = mixc(k, BLACK, .18f * expf(-(sx * sx * 40.f + sy * sy * 900.f)));
        break;
    }
    case ART_PLAY: { /* pale grey with big soft rings, and a crosshair on a target */
        k = mixc(rgb(250, 250, 250), rgb(206, 212, 218), v);
        static const float rings[][3] = {{.14f, .2f, .2f}, {.2f, .86f, .26f}, {.86f, .88f, .17f}, {.5f, .02f, .12f}};
        static const Col tint[] = {{186, 224, 62}, {255, 178, 60}, {236, 120, 196}, {110, 196, 240}};
        for (size_t n = 0; n < 4; n++) {
            float dx = (u - rings[n][0]) * aspect, dy = v - rings[n][1], d = fabsf(sqrtf(dx * dx + dy * dy) - rings[n][2]);
            k = mixc(k, tint[n], clampf(.5f - (d - .014f) / pix, 0, 1) * .9f);
        }
        float tx = (u - .78f) * aspect, ty = v - .28f, d = sqrtf(tx * tx + ty * ty), r = .17f;
        if (d < r + pix) {
            float band = d / r;
            Col c = band < .28f ? rgb(226, 50, 44) : band < .52f ? WHITE : band < .78f ? rgb(255, 128, 0) : WHITE;
            k = mixc(k, c, clampf(.5f - (d - r) / pix, 0, 1));
        }
        float cross = fminf(fabsf(tx), fabsf(ty));
        if (d > r * .4f && d < r * 1.35f) k = mixc(k, rgb(60, 70, 84), clampf(.5f - (cross - pix * 1.1f) / pix, 0, 1));
        break;
    }
    case ART_MUSIC: { /* a warm stage: gold light on deep red, and notes going up */
        k = mixc(rgb(150, 40, 34), rgb(62, 14, 22), v);
        float lx = (u - .5f) * aspect, ly = v + .25f;
        float cone = fabsf(lx) / (ly * .62f);
        k = mixc(k, rgb(255, 214, 120), .42f * (1.f - smooth(.35f, 1.f, cone)) * (1.f - .55f * v));
        static const float notes[][3] = {{.12f, .34f, .05f}, {.26f, .80f, .042f}, {.86f, .28f, .055f}, {.76f, .84f, .04f}, {.5f, .13f, .034f}};
        for (size_t n = 0; n < sizeof notes / sizeof *notes; n++) {
            float r = notes[n][2], x = (u - notes[n][0]) * aspect, y = v - notes[n][1];
            float ex = x * .94f - y * .34f, ey = (x * .34f + y * .94f) * 1.35f;
            float head = sqrtf(ex * ex + ey * ey) - r;
            float stem = fmaxf(fabsf(x - r * .92f) - r * .16f, fmaxf(y, -y - r * 3.4f));
            float flag = fmaxf(fabsf(y + r * 3.1f - (x - r) * .7f) - r * .3f, fmaxf(r * .8f - x, x - r * 2.1f));
            float note = fminf(head, fminf(stem, flag));
            k = mixc(k, rgb(255, 232, 170), clampf(.5f - note / pix, 0, 1) * .95f);
        }
        break;
    }
    case ART_VACATION: { /* a beach: bright sky, the sea, sand and a palm */
        if (v < .52f) k = mixc(rgb(40, 148, 236), rgb(182, 230, 255), v / .52f);
        else k = mixc(rgb(20, 160, 196), rgb(92, 218, 214), (v - .52f) / .24f < 1.f ? (v - .52f) / .24f : 1.f);
        float shore = .76f + .02f * sinf(ux * 7.f) + .05f * (u - .5f);
        k = mixc(k, WHITE, clampf(.5f - (fabsf(v - shore) - .008f) / pix, 0, 1) * .9f);
        if (v > shore) k = mixc(rgb(255, 232, 170), rgb(238, 200, 118), (v - shore) / (1.f - shore));
        float gx = (u - .2f) * aspect, gy = v - .18f, g = sqrtf(gx * gx + gy * gy);
        k = mixc(k, rgb(255, 246, 176), clampf(.5f - (g - .09f) / pix, 0, 1));
        k = mixc(k, WHITE, .5f * expf(-g * g * 18.f));
        float px = (u - .84f) * aspect, t = (v - .3f) / .58f; /* the trunk leans a little */
        if (t > 0 && t < 1) k = mixc(k, rgb(140, 92, 48), clampf(.5f - (fabsf(px + .09f * (1.f - t) * (1.f - t) - .03f) - (.016f + .012f * t)) / pix, 0, 1));
        float hx = px + .06f, hy = v - .3f;
        for (int n = 0; n < 7; n++) { /* its leaves: arcs falling from the top */
            float a = -3.0f + n * .47f, len = .24f, along = cosf(a) * hx + sinf(a) * hy;
            float off = -sinf(a) * hx + cosf(a) * hy, droop = (cosf(a) > 0 ? -1.f : 1.f) * 1.5f * along * along;
            if (along > 0 && along < len)
                k = mixc(k, rgb(30, 142, 62), clampf(.5f - (fabsf(off + droop) - .026f * (1.f - along / len)) / pix, 0, 1));
        }
        break;
    }
    case ART_ONLINE: { /* green with rings spreading out, like a signal */
        k = mixc(rgb(48, 206, 132), rgb(10, 120, 94), v);
        float dx = (u - .5f) * aspect, dy = v - 1.15f, d = sqrtf(dx * dx + dy * dy);
        float f = fmodf(d * 6.f - g_ring_phase, 1.f);
        if (f < 0) f += 1.f;
        k = mixc(k, WHITE, .17f * (1.f - smooth(.07f, .1f, fabsf(f - .5f))));
        break;
    }
    default: { /* any other recomp: deep blue with sparkles */
        k = mixc(rgb(96, 116, 214), rgb(36, 44, 120), v);
        for (uint32_t n = 0; n < 14; n++) {
            float cx = rnd(n * 3 + 7), cy = rnd(n * 3 + 8), r = .01f + .02f * rnd(n * 3 + 9);
            float dx = (u - cx) * aspect, dy = v - cy;
            k = mixc(k, WHITE, clampf(.5f - (sqrtf(dx * dx + dy * dy) - r) / pix, 0, 1) * .6f);
        }
    }
    }
    (void)ux;
    return k;
}

/* ---- tile pictures: the player's own, from the "Tile art" folder next to the hub ---- */
typedef struct {
    int w, h;
    uint32_t* px;   /* 0xAARRGGBB */
    int sw, sh;
    uint32_t* small; /* a few pixels across: stretched, it's a blur, for around a tall cover */
} Picture;
static Picture g_pic[NGAMES];
static BOOL g_pic_own[NGAMES]; /* the player's picture (else a downloaded cover, or none) */
static void free_picture(Picture* p) {
    free(p->px);
    free(p->small);
    memset(p, 0, sizeof *p);
}
/* Averages the picture down to about 12 pixels across. */
static void make_small(Picture* p) {
    p->sw = p->w < 12 ? p->w : 12;
    p->sh = p->h * p->sw / p->w < 1 ? 1 : p->h * p->sw / p->w;
    p->small = malloc((size_t)p->sw * p->sh * 4);
    if (!p->small) return;
    for (int y = 0; y < p->sh; y++)
        for (int x = 0; x < p->sw; x++) {
            int x0 = x * p->w / p->sw, x1 = (x + 1) * p->w / p->sw, y0 = y * p->h / p->sh, y1 = (y + 1) * p->h / p->sh;
            if (x1 <= x0) x1 = x0 + 1;
            if (y1 <= y0) y1 = y0 + 1;
            double r = 0, g = 0, b = 0;
            int n = 0;
            for (int yy = y0; yy < y1; yy++)
                for (int xx = x0; xx < x1; xx++, n++) {
                    uint32_t q = p->px[yy * p->w + xx];
                    r += (q >> 16) & 255; g += (q >> 8) & 255; b += q & 255;
                }
            if (!n) n = 1;
            p->small[y * p->sw + x] = 0xFF000000u | ((uint32_t)(r / n) << 16) | ((uint32_t)(g / n) << 8) | (uint32_t)(b / n);
        }
}

/* ---- box art from GameTDB (the cover site Dolphin uses), for a game with no picture of the player's ---- */
static const wchar_t* game_id(int i) { /* the USA disc each recomp is built from */
    if (!wcscmp(GAMES[i].repo, L"ResortRecomp")) return L"RZTE01";
    if (!wcscmp(GAMES[i].repo, L"PartyRecomp")) return L"SUPE01";
    if (!wcscmp(GAMES[i].repo, L"Party9Recomp")) return L"SSQE01";
    if (!wcscmp(GAMES[i].repo, L"SportsRecomp")) return L"RSPE01";
    if (!wcscmp(GAMES[i].repo, L"PlayRecomp")) return L"RHAE01";
    if (!wcscmp(GAMES[i].repo, L"MusicRecomp")) return L"R64E01";
    if (!wcscmp(GAMES[i].repo, L"VacationRecomp")) return L"SGVEAF";
    return NULL;
}
static void cover_path(int i, wchar_t* out) {
    wchar_t dir[MAX_PATH], name[32];
    path_join(dir, g_dir, L"Tile art\\Covers");
    _snwprintf(name, 32, L"%s.png", game_id(i) ? game_id(i) : L"none");
    path_join(out, dir, name);
}

static void art_dir(wchar_t* out) { path_join(out, g_dir, L"Tile art"); }
static BOOL file_exists(const wchar_t* p);
/* Lower case, letters and digits only: "Wii Sports Resort" -> "wiisportsresort". */
static void norm_name(const wchar_t* s, wchar_t* out, int cap) {
    int n = 0;
    for (; *s && n < cap - 1; s++)
        if (iswalnum(*s)) out[n++] = towlower(*s);
    out[n] = 0;
}
/* A picture is a game's when its name (without the extension) is the game's title or recomp name, with or
   without "Wii" or "Recomp": "Wii Party.png", "party.jpg", "PartyRecomp.jpg", "marioparty9.jpg". */
static BOOL picture_matches(int i, const wchar_t* file_name) {
    wchar_t stem[MAX_PATH], n[MAX_PATH], k[MAX_PATH];
    wcsncpy(stem, file_name, MAX_PATH - 1);
    stem[MAX_PATH - 1] = 0;
    wchar_t* dot = wcsrchr(stem, L'.');
    if (dot) *dot = 0;
    norm_name(stem, n, MAX_PATH);
    if (!n[0]) return FALSE;
    norm_name(GAMES[i].title, k, MAX_PATH);
    if (!wcscmp(n, k) || (!wcsncmp(k, L"wii", 3) && !wcscmp(n, k + 3))) return TRUE;
    norm_name(GAMES[i].repo, k, MAX_PATH);
    if (!wcscmp(n, k)) return TRUE;
    size_t kl = wcslen(k);
    if (kl > 6 && !wcscmp(k + kl - 6, L"recomp")) {
        k[kl - 6] = 0;
        if (!wcscmp(n, k)) return TRUE;
    }
    return FALSE;
}
static BOOL picture_file(const wchar_t* name) {
    const wchar_t* e = wcsrchr(name, L'.');
    return e && (!_wcsicmp(e, L".jpg") || !_wcsicmp(e, L".jpeg") || !_wcsicmp(e, L".png") || !_wcsicmp(e, L".bmp") || !_wcsicmp(e, L".gif"));
}
/* Reads a picture with Windows' own decoders (WIC), shrunk to at most max_w wide. */
static BOOL load_picture(const wchar_t* path, Picture* out, UINT max_w) {
    static const GUID BGRA = {0x6fddc324, 0x4e03, 0x4bfe, {0xb1, 0x85, 0x3d, 0x77, 0x76, 0x8d, 0xc9, 0x0f}}; /* 32bppBGRA */
    static const GUID FACTORY = {0xcacaf262, 0x9370, 0x4615, {0xa1, 0x3b, 0x9f, 0x55, 0x39, 0xda, 0x4c, 0x0a}};
    static const GUID IFACTORY = {0xec5ec8a9, 0xc395, 0x4314, {0x9c, 0x77, 0x54, 0xd7, 0xa9, 0x35, 0xff, 0x70}};
    IWICImagingFactory* f = NULL;
    IWICBitmapDecoder* dec = NULL;
    IWICBitmapFrameDecode* frame = NULL;
    IWICBitmapScaler* sc = NULL;
    IWICFormatConverter* cv = NULL;
    BOOL ok = FALSE;
    UINT w = 0, h = 0;
    out->px = NULL;
    if (FAILED(CoCreateInstance(&FACTORY, NULL, CLSCTX_INPROC_SERVER, &IFACTORY, (void**)&f))) return FALSE;
    if (FAILED(IWICImagingFactory_CreateDecoderFromFilename(f, path, NULL, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &dec))) goto done;
    if (FAILED(IWICBitmapDecoder_GetFrame(dec, 0, &frame)) || FAILED(IWICBitmapFrameDecode_GetSize(frame, &w, &h)) || !w || !h) goto done;
    IWICBitmapSource* src = (IWICBitmapSource*)frame;
    if (w > max_w) {
        UINT nh = (UINT)((ULONGLONG)h * max_w / w);
        if (FAILED(IWICImagingFactory_CreateBitmapScaler(f, &sc)) ||
            FAILED(IWICBitmapScaler_Initialize(sc, src, max_w, nh ? nh : 1, WICBitmapInterpolationModeFant))) goto done;
        src = (IWICBitmapSource*)sc;
        w = max_w;
        h = nh ? nh : 1;
    }
    if (FAILED(IWICImagingFactory_CreateFormatConverter(f, &cv)) ||
        FAILED(IWICFormatConverter_Initialize(cv, src, &BGRA, WICBitmapDitherTypeNone, NULL, 0, WICBitmapPaletteTypeCustom))) goto done;
    out->px = malloc((size_t)w * h * 4);
    if (out->px && SUCCEEDED(IWICFormatConverter_CopyPixels(cv, NULL, w * 4, w * h * 4, (BYTE*)out->px))) {
        out->w = (int)w;
        out->h = (int)h;
        ok = TRUE;
    } else {
        free(out->px);
        out->px = NULL;
    }
done:
    if (cv) IWICFormatConverter_Release(cv);
    if (sc) IWICBitmapScaler_Release(sc);
    if (frame) IWICBitmapFrameDecode_Release(frame);
    if (dec) IWICBitmapDecoder_Release(dec);
    IWICImagingFactory_Release(f);
    return ok;
}
static void ensure_art_folder(void) {
    wchar_t dir[MAX_PATH], note[MAX_PATH];
    art_dir(dir);
    CreateDirectoryW(dir, NULL);
    path_join(note, dir, L"Put tile pictures here.txt");
    if (!file_exists(note)) {
        const char* t = "Put a picture for each game here (.jpg, .png, .bmp or .gif) and Recomp Hub shows it on that game's tile.\r\n"
                        "Name it after the game, for example:\r\n"
                        "  Wii Sports Resort.jpg   (or resort.jpg)\r\n"
                        "  Wii Party.jpg           (or party.jpg)\r\n"
                        "  Mario Party 9.jpg       (or marioparty9.jpg)\r\n"
                        "  Wii Sports.jpg          (or sports.jpg)\r\n"
                        "  Wii Play.jpg            (or play.jpg)\r\n"
                        "  Wii Music.jpg           (or music.jpg)\r\n"
                        "  Go Vacation.jpg         (or govacation.jpg)\r\n"
                        "Wide pictures fit best (about 4:3).\r\n"
                        "A game without a picture here shows its box art, downloaded from GameTDB into the Covers folder.\r\n";
        write_file(note, t, (DWORD)strlen(t));
    }
}
static void invalidate_tile_cache(void);
/* (Re)reads the pictures; TRUE if any game's picture changed. */
static BOOL load_tile_pictures(void) {
    wchar_t dir[MAX_PATH], pat[MAX_PATH], found[NGAMES][MAX_PATH];
    static FILETIME stamp[NGAMES];
    static wchar_t had[NGAMES][MAX_PATH];
    FILETIME when[NGAMES];
    memset(found, 0, sizeof found);
    memset(when, 0, sizeof when);
    art_dir(dir);
    path_join(pat, dir, L"*");
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW(pat, &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || !picture_file(fd.cFileName)) continue;
            for (int i = 0; i < NGAMES; i++)
                if (!found[i][0] && picture_matches(i, fd.cFileName)) {
                    path_join(found[i], dir, fd.cFileName);
                    when[i] = fd.ftLastWriteTime;
                }
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    BOOL changed = FALSE;
    for (int i = 0; i < NGAMES; i++) {
        g_pic_own[i] = found[i][0] != 0;
        if (!found[i][0] && game_id(i)) { /* no picture of the player's: the downloaded box art, if there is one */
            WIN32_FILE_ATTRIBUTE_DATA a;
            cover_path(i, found[i]);
            if (GetFileAttributesExW(found[i], GetFileExInfoStandard, &a)) when[i] = a.ftLastWriteTime;
            else found[i][0] = 0;
        }
        if (!wcscmp(found[i], had[i]) && (!found[i][0] || !CompareFileTime(&when[i], &stamp[i]))) continue; /* same as before */
        free_picture(&g_pic[i]);
        if (found[i][0] && load_picture(found[i], &g_pic[i], 1024)) make_small(&g_pic[i]);
        wcscpy(had[i], found[i]);
        stamp[i] = when[i];
        changed = TRUE;
    }
    if (changed) invalidate_tile_cache();
    return changed;
}
static Col sample(const uint32_t* px, int w, int h, float u, float v);
/* The picture at (u, v) of a tile w/h = aspect, ih pixels high. A wide picture fills it (cropped to fit, centred).
   A tall one, like box art, is shown whole in the middle, with a soft shadow, over a dimmed blur of itself. */
static Col picture_at(const Picture* p, float u, float v, float aspect, float ih) {
    float ia = (float)p->w / p->h;
    if (ia < aspect * .75f && p->small) {
        float iw = aspect * ih, bh = ih * .9f, bw = bh * ia; /* the box, in pixels */
        float px = u * iw - iw / 2, py = v * ih - ih / 2;
        float d = sd_round_box(px, py, bw / 2, bh / 2, ih * .015f);
        Col back = mixc(sample(p->small, p->sw, p->sh, .5f + (u - .5f) * aspect / ia * .55f, .5f + (v - .5f) * .55f), BLACK, .3f);
        back = mixc(back, BLACK, .45f * (1.f - smooth(0.f, ih * .07f, sd_round_box(px, py - ih * .015f, bw / 2, bh / 2, ih * .015f))));
        if (d > .5f) return back;
        Col front = sample(p->px, p->w, p->h, (px + bw / 2) / bw, (py + bh / 2) / bh);
        return mixc(back, front, clampf(.5f - d, 0, 1));
    }
    if (ia > aspect) u = .5f + (u - .5f) * aspect / ia;
    else v = .5f + (v - .5f) * ia / aspect;
    return sample(p->px, p->w, p->h, u, v);
}
/* Smooth (bilinear) sampling at (u, v) in 0..1; see-through parts come out on light grey. */
static Col sample(const uint32_t* px, int w, int h, float u, float v) {
    struct { int w, h; const uint32_t* px; } q = {w, h, px}, *p = &q;
    float x = clampf(u * p->w - .5f, 0, (float)p->w - 1), y = clampf(v * p->h - .5f, 0, (float)p->h - 1);
    int x0 = (int)x, y0 = (int)y, x1 = x0 + 1 < p->w ? x0 + 1 : x0, y1 = y0 + 1 < p->h ? y0 + 1 : y0;
    float fx = x - x0, fy = y - y0;
    uint32_t a = p->px[y0 * p->w + x0], b = p->px[y0 * p->w + x1], c = p->px[y1 * p->w + x0], d = p->px[y1 * p->w + x1];
#define CH(q, s) ((float)(((q) >> (s)) & 255))
#define LERP2(s) ((CH(a, s) * (1 - fx) + CH(b, s) * fx) * (1 - fy) + (CH(c, s) * (1 - fx) + CH(d, s) * fx) * fy)
    Col k = rgb(LERP2(16), LERP2(8), LERP2(0));
    float al = LERP2(24) / 255.f;
#undef LERP2
#undef CH
    return mixc(rgb(236, 236, 236), k, al); /* see-through parts on light grey */
}

/* ---- tiles ---- */
/* What's inside a tile's rim at (u, v): the picture or drawn art, with gloss over the top. */
static Col tile_pixel(int who, float u, float v, float aspect, float pix) {
    Col k;
    if (who >= 0 && g_pic[who].px) k = picture_at(&g_pic[who], u, v, aspect, 1.f / pix);
    else k = art_at(who >= 0 ? game_art(who) : who == -2 ? ART_OTHER : ART_ONLINE, u, v, aspect, pix);
    float gx = (u - .5f) / .98f, gy = (v + .62f) / 1.08f;
    return mixc(k, WHITE, (who >= 0 && g_pic[who].px ? .13f : .2f) * (1.f - smooth(.96f, 1.0f, sqrtf(gx * gx + gy * gy))));
}
/* Each game tile's inside, kept at the size it was last drawn (redrawn only when that changes). */
typedef struct { int w, h; uint32_t* px; } TileCache;
static TileCache g_tc[NGAMES][2]; /* the home screen's size and the game page's */
static BOOL g_layer_ok; /* render_channels' kept picture of what isn't moving */
static void invalidate_tile_cache(void) {
    g_layer_ok = FALSE;
    for (int i = 0; i < NGAMES; i++)
        for (int j = 0; j < 2; j++) g_tc[i][j].w = 0;
}
typedef struct { int who, w, h; uint32_t* px; } InsideJob;
static void inside_rows(const void* a, int y0, int y1) {
    const InsideJob* t = a;
    for (int y = y0; y < y1; y++)
        for (int x = 0; x < t->w; x++) {
            Col k = tile_pixel(t->who, (x + .5f) / t->w, (y + .5f) / t->h, (float)t->w / t->h, 1.f / t->h);
            t->px[y * t->w + x] = ((uint32_t)clampf(k.r, 0, 255) << 16) | ((uint32_t)clampf(k.g, 0, 255) << 8) | (uint32_t)clampf(k.b, 0, 255);
        }
}
static const uint32_t* tile_inside(int who, int iw, int ih) {
    if (who < 0 || iw <= 0 || ih <= 0) return NULL;
    TileCache* t = &g_tc[who][0];
    if (!(t->w == iw && t->h == ih)) {
        TileCache* o = &g_tc[who][1];
        if (o->w == iw && o->h == ih) return o->px;
        /* replace the one not used last: keep both a resting size and a growing one */
        TileCache tmp = *t; *t = *o; *o = tmp;
        free(t->px);
        t->px = malloc((size_t)iw * ih * 4);
        if (!t->px) { t->w = 0; return NULL; }
        t->w = iw;
        t->h = ih;
        InsideJob job = {who, iw, ih, t->px};
        par_rows(inside_rows, &job, 0, ih);
    }
    return t->px;
}

/* What draw_tile, draw_channel and draw_shape hand to the cores. */
typedef struct {
    Canvas* c;
    float x, y, w, h, radius, lit, shine, op, bw, shadow;
    int who;
    const uint32_t* inside;
    Col top, bot, border;
} Shape;

/* A tile: soft shadow, a dark rim (blue and glowing as lit goes to 1), a silver bevel, then the picture.
   who: a game, or -1 for Play online. shine: where a sweep of light is across it (< 0: none); op: 0..1. */
static void draw_tile_rows(const void* a, int y0, int y1) {
    const Shape* q_ = a;
    Canvas* c = q_->c;
    float x = q_->x, y = q_->y, w = q_->w, h = q_->h;
    float radius = q_->radius, lit = q_->lit, shine = q_->shine, op = q_->op;
    int who = q_->who;
    const uint32_t* inside = q_->inside;
    float rim = fs(3.f), bevel = fs(4.f), pad = fs(16.f);
    float cx = x + w / 2, cy = y + h / 2, hw = w / 2, hh = h / 2;
    int ix = (int)roundf(x + rim + bevel), iy = (int)roundf(y + rim + bevel);
    int iw = (int)roundf(w - 2 * (rim + bevel)), ih = (int)roundf(h - 2 * (rim + bevel));
    Col rim_col = mixc(rgb(74, 74, 74), rgb(28, 160, 232), lit);
    float glow = lit * (.62f + .2f * sinf((float)g_anim_t * 4.5f));
    for (int py = y0; py < y1; py++) {
        for (int px = (int)(x - pad); px < (int)(x + w + pad); px++) {
            if (px < -c->ox || px >= c->w - c->ox) continue;
            float fx = px + .5f - cx, fy = py + .5f - cy;
            put(c, px, py, BLACK, op * .26f * (1.f - smooth(-fs(2.f), fs(12.f), sd_round_box(fx, fy - fs(5.f), hw, hh, radius))));
            float d = sd_round_box(fx, fy, hw, hh, radius);
            if (glow > 0 && d > 0) put(c, px, py, rgb(40, 180, 245), op * glow * (1.f - smooth(0.f, fs(12.f), d)));
            float cov = clampf(.5f - d, 0, 1) * op;
            if (cov <= 0) continue;
            float in = -d;
            int qx = px - ix, qy = py - iy;
            Col pic = rim_col;
            if (qx >= 0 && qy >= 0 && qx < iw && qy < ih) {
                float u = (qx + .5f) / iw, v = (qy + .5f) / ih;
                if (inside) {
                    uint32_t q = inside[qy * iw + qx];
                    pic = rgb((float)((q >> 16) & 255), (float)((q >> 8) & 255), (float)(q & 255));
                } else {
                    pic = tile_pixel(who, u, v, (float)iw / ih, 1.f / ih);
                }
                if (shine > -1.f) {
                    float s = u * .7f + v * .5f - shine;
                    pic = mixc(pic, WHITE, .5f * expf(-s * s * 60.f));
                }
            }
            pic = mixc(pic, BLACK, .16f * (1.f - smooth(0.f, fs(6.f), in - rim - bevel))); /* inner shade */
            Col silver = mixc(rgb(252, 252, 252), rgb(192, 192, 196), (in - rim) / bevel);
            Col k = mixc(rim_col, silver, clampf(in - rim + .5f, 0, 1));
            k = mixc(k, pic, clampf(in - rim - bevel + .5f, 0, 1));
            put(c, px, py, k, cov);
        }
    }
}
static void draw_tile(Canvas* c, float x, float y, float w, float h, float radius, int who, float lit, float shine, float op) {
    if (op <= .01f || w < 16 || h < 16) return;
    x = roundf(x); y = roundf(y); w = roundf(w); h = roundf(h);
    float edge = fs(3.f) + fs(4.f), pad = fs(16.f); /* rim and bevel */
    Shape s = {.c = c, .x = x, .y = y, .w = w, .h = h, .radius = radius, .who = who, .lit = lit, .shine = shine, .op = op};
    s.inside = tile_inside(who, (int)roundf(w - 2 * edge), (int)roundf(h - 2 * edge));
    int y0 = (int)(y - pad), y1 = (int)ceilf(y + h + pad);
    if (y0 < -c->oy) y0 = -c->oy;
    if (y1 > c->h - c->oy) y1 = c->h - c->oy;
    par_rows(draw_tile_rows, &s, y0, y1);
}

/* A plain rounded shape: optional shadow, top-to-bottom gradient, border. */
static void draw_shape_rows(const void* a, int y0, int y1) {
    const Shape* q_ = a;
    Canvas* c = q_->c;
    float x = q_->x, y = q_->y, w = q_->w, h = q_->h;
    float radius = q_->radius, bw = q_->bw, shadow = q_->shadow;
    Col top = q_->top, bot = q_->bot, border = q_->border;
    float pad = fs(10.f), cx = x + w / 2, cy = y + h / 2;
    for (int py = y0; py < y1; py++)
        for (int px = (int)(x - pad); px < (int)(x + w + pad); px++) {
            float fx = px + .5f - cx, fy = py + .5f - cy;
            if (shadow > 0) put(c, px, py, BLACK, shadow * (1.f - smooth(-fs(1.f), fs(8.f), sd_round_box(fx, fy - fs(3.f), w / 2, h / 2, radius))));
            float d = sd_round_box(fx, fy, w / 2, h / 2, radius), cov = clampf(.5f - d, 0, 1);
            if (cov <= 0) continue;
            Col k = mixc(top, bot, (py + .5f - y) / h);
            if (bw > 0) k = mixc(border, k, clampf(-d - bw + .5f, 0, 1));
            put(c, px, py, k, cov);
        }
}
static void draw_shape(Canvas* c, float x, float y, float w, float h, float radius, Col top, Col bot, Col border, float bw, float shadow) {
    float pad = fs(10.f);
    Shape s = {.c = c, .x = x, .y = y, .w = w, .h = h, .radius = radius, .top = top, .bot = bot, .border = border, .bw = bw, .shadow = shadow};
    int y0 = (int)(y - pad), y1 = (int)ceilf(y + h + pad);
    if (y0 < -c->oy) y0 = -c->oy;
    if (y1 > c->h - c->oy) y1 = c->h - c->oy;
    par_rows(draw_shape_rows, &s, y0, y1);
}

/* A tick box or radio button, size pixels across, at (x, y): Windows' own don't grow with the layout. */
static void draw_check(Canvas* c, float x, float y, float size, BOOL on, BOOL radio, BOOL hot) {
    float r = radio ? size / 2 : size * .2f;
    BOOL fill = on && !radio;
    draw_shape(c, x, y, size, size, r, fill ? rgb(30, 144, 230) : WHITE, fill ? rgb(0, 104, 196) : rgb(244, 244, 244),
               hot || on ? rgb(0, 112, 204) : rgb(120, 120, 120), size * (on && radio ? .28f : .075f), 0);
    if (fill) {
        fill_capsule(c, x + size * .26f, y + size * .52f, x + size * .43f, y + size * .7f, size * .06f, WHITE);
        fill_capsule(c, x + size * .43f, y + size * .7f, x + size * .75f, y + size * .32f, size * .06f, WHITE);
    }
}

/* ---- text on top ---- */
static HFONT g_font_heading, g_font_pill, g_font_sym, g_font_link, g_font_clock, g_font_date;
static void text_in(HDC dc, const wchar_t* s, int x, int y, int w, int h, HFONT f, COLORREF k, UINT fmt) {
    SelectObject(dc, f);
    SetTextColor(dc, k);
    RECT r = {x, y, x + w, y + h};
    DrawTextW(dc, s, -1, &r, fmt | DT_NOPREFIX);
}
/* A tile's title: big and white, on one line or split over two, shrunk until it fits. */
static void tile_title(HDC dc, const wchar_t* title, int x, int y, int w, int h, int max_px, COLORREF shadow) {
    wchar_t lines[2][96] = {{0}};
    int nl = 1, size = max_px;
    HFONT f = NULL;
    for (; size >= 14; size -= 2) {
        if (f) DeleteObject(f);
        f = CreateFontW(-size, 0, 0, 0, FW_BLACK, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI Black");
        SelectObject(dc, f);
        SIZE sz;
        GetTextExtentPoint32W(dc, title, (int)wcslen(title), &sz);
        if (sz.cx <= w) { nl = 1; wcsncpy(lines[0], title, 95); break; }
        /* the split with the shortest longer line */
        int best = -1, best_w = 1 << 30;
        for (int i = 0; title[i]; i++) {
            if (title[i] != L' ') continue;
            SIZE a, b;
            GetTextExtentPoint32W(dc, title, i, &a);
            GetTextExtentPoint32W(dc, title + i + 1, (int)wcslen(title + i + 1), &b);
            int m = a.cx > b.cx ? a.cx : b.cx;
            if (m < best_w) { best_w = m; best = i; }
        }
        if (best >= 0 && best_w <= w) {
            nl = 2;
            wcsncpy(lines[0], title, best < 95 ? best : 95);
            lines[0][best < 95 ? best : 95] = 0;
            wcsncpy(lines[1], title + best + 1, 95);
            break;
        }
    }
    if (size < 14) { nl = 1; wcsncpy(lines[0], title, 95); }
    TEXTMETRICW tm;
    GetTextMetricsW(dc, &tm);
    int lh = tm.tmHeight - tm.tmInternalLeading / 2, top = y + (h - lh * nl) / 2, off = S(2);
    for (int i = 0; i < nl; i++) {
        text_in(dc, lines[i], x + off, top + i * lh + off, w, lh + S(4), f, shadow, DT_CENTER | DT_SINGLELINE);
        text_in(dc, lines[i], x, top + i * lh, w, lh + S(4), f, RGB(255, 255, 255), DT_CENTER | DT_SINGLELINE);
    }
    DeleteObject(f);
}

/* ================= menu music ================= */
#define MUSIC_ALIAS L"recomphub_bgm"
static wchar_t g_songs[64][MAX_PATH];
static int g_nsongs, g_song = -1;
static BOOL g_music_open, g_music_paused, g_music_away;

static void music_dir(wchar_t* out) { path_join(out, g_dir, L"Music"); }
static BOOL music_file(const wchar_t* name) {
    const wchar_t* e = wcsrchr(name, L'.');
    return e && (!_wcsicmp(e, L".mp3") || !_wcsicmp(e, L".wav") || !_wcsicmp(e, L".wma"));
}
static int cmp_path(const void* a, const void* b) { return _wcsicmp((const wchar_t*)a, (const wchar_t*)b); }
/* The songs in a folder (.mp3, .wav, .wma), sorted by name. */
static int list_music(const wchar_t* dir, wchar_t (*out)[MAX_PATH], int cap) {
    wchar_t pat[MAX_PATH];
    path_join(pat, dir, L"*");
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW(pat, &fd);
    int n = 0;
    if (h == INVALID_HANDLE_VALUE) return 0;
    do {
        if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && music_file(fd.cFileName) && n < cap) path_join(out[n++], dir, fd.cFileName);
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    qsort(out, n, sizeof *out, cmp_path);
    return n;
}
/* The Music folder next to the hub, with a note saying what it's for. */
static void ensure_music_folder(void) {
    wchar_t dir[MAX_PATH], note[MAX_PATH];
    music_dir(dir);
    CreateDirectoryW(dir, NULL);
    path_join(note, dir, L"Put menu music here.txt");
    if (!file_exists(note)) {
        const char* t = "Put songs in this folder (.mp3, .wav or .wma) and Recomp Hub plays them as menu music.\r\n"
                        "With more than one, they play in turn, by name. The music button on the home screen turns it on and off.\r\n";
        write_file(note, t, (DWORD)strlen(t));
    }
}
static BOOL music_on(void) {
    wchar_t v[8];
    hub_get("music", v, 8);
    return wcscmp(v, L"0") != 0;
}
static void music_close(void) {
    if (g_music_open) mciSendStringW(L"close " MUSIC_ALIAS, NULL, 0, NULL);
    g_music_open = g_music_paused = FALSE;
}
static BOOL music_open_song(int i) {
    music_close();
    wchar_t cmd[MAX_PATH + 64];
    _snwprintf(cmd, MAX_PATH + 64, L"open \"%s\" type mpegvideo alias " MUSIC_ALIAS, g_songs[i]);
    if (mciSendStringW(cmd, NULL, 0, NULL)) return FALSE;
    g_music_open = TRUE;
    g_song = i;
    mciSendStringW(L"setaudio " MUSIC_ALIAS L" volume to 450", NULL, 0, NULL);
    return mciSendStringW(L"play " MUSIC_ALIAS L" notify", NULL, 0, g_wnd) == 0;
}
/* Starts the next song (the first, the first time); with one song, that's the same one again. */
static void music_next(void) {
    music_close();
    wchar_t dir[MAX_PATH];
    music_dir(dir);
    g_nsongs = list_music(dir, g_songs, 64);
    for (int tries = 0; tries < g_nsongs; tries++)
        if (music_open_song((g_song + 1 + tries) % g_nsongs)) return;
    music_close();
}
static void music_pause(void) {
    if (g_music_open && !g_music_paused) mciSendStringW(L"pause " MUSIC_ALIAS, NULL, 0, NULL);
    g_music_paused = g_music_open;
}
/* Carries on where it paused (play, not resume, so it still says when the song ends), or starts a song. */
static void music_resume(void) {
    if (!music_on()) return;
    if (g_music_open && g_music_paused) {
        mciSendStringW(L"play " MUSIC_ALIAS L" notify", NULL, 0, g_wnd);
        g_music_paused = FALSE;
    } else if (!g_music_open) {
        music_next();
    }
}

/* ================= the click ================= */
/* Opening a tile plays a short chime: two quick bell notes (E6 then B6) over a soft pop. It's made here, as a .wav
   in memory, so no sound file comes with the hub. */
#define CLICK_RATE 44100
#define CLICK_SAMPLES (CLICK_RATE * 28 / 100)
static unsigned char* g_click_wav;
static DWORD g_click_len;
static float bell(float t, float f) {
    if (t < 0) return 0.f;
    const float tau = 6.2831853f;
    float env = (1.f - expf(-t * 900.f)) * expf(-t * 15.f);
    return env * (sinf(tau * f * t) + .25f * sinf(tau * 2.f * f * t) * expf(-t * 25.f) + .08f * sinf(tau * 3.f * f * t) * expf(-t * 40.f));
}
static float click_sample(float t) {
    float s = bell(t, 1318.5f) + .75f * bell(t - .055f, 1975.5f);
    s += .45f * expf(-t * 70.f) * sinf(6.2831853f * 190.f * t) * (1.f - expf(-t * 2000.f)); /* the pop */
    float fade = t > .24f ? 1.f - (t - .24f) / .04f : 1.f; /* to silence at the very end */
    return s * .24f * clampf(fade, 0.f, 1.f);
}
static void make_click(void) {
    DWORD data = CLICK_SAMPLES * 2;
    unsigned char* w = malloc(44 + data);
    if (!w) return;
    DWORD v;
    WORD h;
    memcpy(w, "RIFF", 4); v = 36 + data; memcpy(w + 4, &v, 4); memcpy(w + 8, "WAVEfmt ", 8);
    v = 16; memcpy(w + 16, &v, 4); h = 1; memcpy(w + 20, &h, 2); memcpy(w + 22, &h, 2); /* PCM, mono */
    v = CLICK_RATE; memcpy(w + 24, &v, 4); v = CLICK_RATE * 2; memcpy(w + 28, &v, 4);
    h = 2; memcpy(w + 32, &h, 2); h = 16; memcpy(w + 34, &h, 2);
    memcpy(w + 36, "data", 4); memcpy(w + 40, &data, 4);
    for (int n = 0; n < CLICK_SAMPLES; n++) {
        short q = (short)(clampf(click_sample((float)n / CLICK_RATE), -1.f, 1.f) * 32767.f);
        memcpy(w + 44 + n * 2, &q, 2);
    }
    g_click_wav = w;
    g_click_len = 44 + data;
}
static void play_click(void) {
    if (!g_click_wav) make_click();
    if (g_click_wav) PlaySoundW((LPCWSTR)g_click_wav, NULL, SND_MEMORY | SND_ASYNC | SND_NODEFAULT);
}

/* ================= the screens ================= */
/* g_page: a game (0..NGAMES-1), PAGE_ONLINE, or PAGE_HOME, the "Which game would you like to play?" screen. */
enum { HIT_ONLINE = NGAMES, HIT_BACK = 50, HIT_MUSIC, HIT_MUSICDIR, HIT_AUTOUPDATE, HIT_ARTDIR, HIT_OPTIONS, HIT_PREV, HIT_NEXT, HIT_FULL, HIT_QUIT, HIT_DOT0 };
/* The home screen's look: the Wii Menu's channels (the default), or the classic big tiles. */
static BOOL look_wii(void) {
    wchar_t v[16] = L"";
    hub_get("look", v, 16);
    return wcscmp(v, L"classic") != 0;
}
static void go_back(void); /* hub.c: from a game's mods to the game, otherwise home */
static int g_mods_game; /* the game whose Mods page is open (modhub.c) */
static int g_home_page; /* which page of tiles the home screen shows */
typedef struct { int x, y, w, h, id; } Hit; /* in pixels */
static Hit g_hits[24];
static int g_nhits, g_hover = -1, g_sel = -1, g_pressed = -1, g_last_tile = 0;
static BOOL g_tracking;
static BOOL g_full;     /* full screen */
static int g_ox, g_oy;  /* the layout's corner in the window: 0, 0 unless full screen has room to spare */
static void set_full(BOOL on); /* hub.c */
static wchar_t g_note[NGAMES + 1][160]; /* the line under each tile, and the online button's */
static BOOL g_note_hot[NGAMES + 1];     /* an update is waiting: shown in blue */
static HBITMAP g_cache;
static void* g_cache_bits;
static uint32_t* g_bg; /* the striped background, made once per window size */
static int g_cache_w, g_cache_h;
static BOOL g_dirty = TRUE;
static void refresh_page(void);
static void anim_kick(void);

static void redraw(void) {
    g_dirty = TRUE;
    if (g_wnd) InvalidateRect(g_wnd, NULL, FALSE);
    anim_kick();
}

/* Layout, in 96-DPI units, of the 880 x 528 window. Tiles are wide (about 4:3), like the pictures. */
#define CLIENT_W 880
#define CLIENT_H 528
#define TILE_Y 104
#define TILE_GAP 28
#define ONLINE_W 320
#define ONLINE_H 62
#define ONLINE_Y 368
#define CARD_X 272
#define CARD_W 600
#define SIDE_X 20
#define SIDE_Y 84
#define SIDE_W 232
#define SIDE_H 170
#define ARROW_W 44
#define ARROW_H 64
#define DOTS_Y 340
static int tile_w(void) {
    int w = (CLIENT_W - 2 * (ARROW_W + 24) - (PER_PAGE - 1) * TILE_GAP) / PER_PAGE;
    return w > 240 ? 240 : w;
}
static int tile_h(void) { return tile_w() * 72 / 100; }
static int page_of(int game) { return game / PER_PAGE; }
static BOOL on_page(int game) { return game >= 0 && game < NGAMES && page_of(game) == g_home_page; }
/* Where game i's tile sits on its page: the page's tiles side by side, centred (a page of one has it in the middle). */
static int tile_x(int i) {
    int first = page_of(i) * PER_PAGE, n = NGAMES - first < PER_PAGE ? NGAMES - first : PER_PAGE;
    int tw = tile_w(), total = n * tw + (n - 1) * TILE_GAP;
    return (CLIENT_W - total) / 2 + (i - first) * (tw + TILE_GAP);
}
static int arrow_y(void) { return TILE_Y + tile_h() / 2 - ARROW_H / 2; }
static int dot_x(int page) { return CLIENT_W / 2 - (HOME_PAGES * 22 - 8) / 2 + page * 22; }
/* ---- the Wii Menu look: a 4 x 3 grid of channels, then the bar with the clock ---- */
#define CH_COLS 4
#define CH_ROWS 3
#define CH_W 192
#define CH_H 112
#define CH_GAP 12
#define CH_X0 ((CLIENT_W - CH_COLS * CH_W - (CH_COLS - 1) * CH_GAP) / 2)
#define CH_Y0 22
#define BAR_TOP 446
#define POD_R 56
#define POD_Y 490
#define POD_LX 88
#define POD_RX (CLIENT_W - 88)
static int ch_items(void) { return NGAMES + 1; } /* the games, then Play online */
static int ch_item_id(int k) { return k < NGAMES ? k : HIT_ONLINE; }
static int ch_x(int k) { return CH_X0 + (k % CH_COLS) * (CH_W + CH_GAP); }
static int ch_y(int k) { return CH_Y0 + (k / CH_COLS % CH_ROWS) * (CH_H + CH_GAP); }

/* The small round buttons: full screen, and Close while it's full (there's no title bar to do it). */
static void mini_button(int id, int* x, int* y, int* r) {
    BOOL wii = look_wii();
    *x = id == HIT_FULL ? (wii ? CLIENT_W - 180 : 856) : (wii ? 180 : 816);
    *y = wii ? POD_Y : 28;
    *r = wii ? 20 : 15;
}
static void add_hit(int x, int y, int w, int h, int id) {
    if (g_nhits < 24) g_hits[g_nhits++] = (Hit){S(x), S(y), S(w), S(h), id};
}
static void layout_hits(void) {
    g_nhits = 0;
    if (g_page == PAGE_HOME)
        for (int id = HIT_FULL; id <= (g_full ? HIT_QUIT : HIT_FULL); id++) {
            int x, y, r;
            mini_button(id, &x, &y, &r);
            add_hit(x - r, y - r, 2 * r, 2 * r, id);
        }
    if (g_page == PAGE_HOME && look_wii()) {
        for (int k = 0; k < ch_items() && k < CH_COLS * CH_ROWS; k++) add_hit(ch_x(k), ch_y(k), CH_W, CH_H, ch_item_id(k));
        add_hit(POD_LX - 40, POD_Y - 40, 80, 80, HIT_OPTIONS);
        add_hit(POD_RX - 40, POD_Y - 40, 80, 80, HIT_MUSIC);
    } else if (g_page == PAGE_HOME) {
        add_hit(CLIENT_W / 2 - 60, 474, 120, 20, HIT_OPTIONS);
        for (int i = 0; i < NGAMES; i++)
            if (on_page(i)) add_hit(tile_x(i), TILE_Y, tile_w(), tile_h() + 36, i);
        if (g_home_page > 0) add_hit(14, arrow_y(), ARROW_W, ARROW_H, HIT_PREV);
        if (g_home_page < HOME_PAGES - 1) add_hit(CLIENT_W - 14 - ARROW_W, arrow_y(), ARROW_W, ARROW_H, HIT_NEXT);
        if (HOME_PAGES > 1)
            for (int p = 0; p < HOME_PAGES; p++) add_hit(dot_x(p) - 4, DOTS_Y - 6, 22, 24, HIT_DOT0 + p);
        add_hit((CLIENT_W - ONLINE_W) / 2, ONLINE_Y, ONLINE_W, ONLINE_H, HIT_ONLINE);
        add_hit(22, 484, 250, 26, HIT_AUTOUPDATE);
        add_hit(816, 474, 40, 40, HIT_MUSIC);
        add_hit(676, 496, 132, 20, HIT_MUSICDIR);
        add_hit(CLIENT_W / 2 - 80, 496, 160, 20, HIT_ARTDIR);
    } else {
        add_hit(24, 18, 120, 44, HIT_BACK);
    }
}
static int hit_at(int x, int y) { /* a point in the window, in pixels */
    x -= g_ox;
    y -= g_oy;
    for (int i = 0; i < g_nhits; i++)
        if (x >= g_hits[i].x && y >= g_hits[i].y && x < g_hits[i].x + g_hits[i].w && y < g_hits[i].y + g_hits[i].h) return g_hits[i].id;
    return -1;
}

/* ---- animation ----
   Values ease toward their targets each frame (about 60 a second) while anything moves; when nothing does, the
   timer stops and nothing is drawn until something changes. */
#define TIMER_ANIM 9
typedef struct { float scale, lit; double lit_since; } TileAnim;
static TileAnim g_ta[NGAMES + 1]; /* the games' tiles, then Play online */
static double g_intro_t0 = -100, g_intro_len = .55, g_intro_gap = .09; /* tiles dropping in */
static double g_page_t0 = -100;   /* a page's Back button and tile sliding in */
static double g_launch_t0 = -100; /* a picked tile zooming before its page opens */
static int g_launch = -1;
static double g_anim_last;
static BOOL g_anim_on, g_app_active = TRUE;

static double now_s(void) {
    static LARGE_INTEGER f;
    LARGE_INTEGER t;
    if (!f.QuadPart) QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&t);
    return (double)t.QuadPart / (double)f.QuadPart;
}
static float ease_out_cubic(float x) { x = clampf(x, 0, 1); return 1.f - (1.f - x) * (1.f - x) * (1.f - x); }
static float ease_out_back(float x) { x = clampf(x, 0, 1) - 1.f; return 1.f + 2.70158f * x * x * x + 1.70158f * x * x; }
static float tile_scale_target(int i) {
    return 1.f + (g_sel == i ? .06f : 0.f) - (g_pressed == i && g_hover == i ? .05f : 0.f);
}
/* Tiles drop in left to right across their page, then the Play online button. */
static float intro_at(int i, double t) {
    int k = i < NGAMES ? i % PER_PAGE : PER_PAGE;
    return (float)((t - g_intro_t0 - k * g_intro_gap) / g_intro_len);
}
static void start_intro(double len, double gap) {
    g_intro_len = len;
    g_intro_gap = gap;
    g_intro_t0 = now_s();
    for (int i = 0; i <= NGAMES; i++) { g_ta[i].scale = 1.f; g_ta[i].lit = 0.f; }
}
static void set_sel(int s) {
    if (s == g_sel) return;
    g_sel = s;
    if (s >= 0 && s <= NGAMES) g_ta[s].lit_since = now_s();
    if (s >= 0 && s < NGAMES) g_last_tile = s;
}
/* Something moving: tiles dropping in, a page sliding in, a zoom, or a size or glow still easing. */
static BOOL anim_moving(void) {
    double t = now_s();
    if (g_page == PAGE_HOME && intro_at(NGAMES, t + g_intro_gap) < 1.f) return TRUE;
    if (t - g_page_t0 < .4 || g_launch >= 0) return TRUE;
    for (int i = 0; i <= NGAMES; i++) {
        float lt = g_page == PAGE_HOME && g_sel == i ? 1.f : 0.f;
        if (fabsf(g_ta[i].scale - tile_scale_target(i)) > .002f || fabsf(g_ta[i].lit - lt) > .004f) return TRUE;
    }
    return FALSE;
}
/* A picked tile's glow breathing and light sweeping over it: slower frames are enough. */
static BOOL anim_ambient(void) { return g_page == PAGE_HOME && g_sel >= 0 && g_app_active && !IsIconic(g_wnd); }
static UINT g_anim_ms;
static void anim_kick(void) {
    if (g_anim_on || !g_wnd) return;
    UINT ms = anim_moving() ? 15 : anim_ambient() ? 33 : 0;
    if (!ms) return;
    g_anim_last = now_s();
    g_anim_ms = ms;
    g_anim_on = SetTimer(g_wnd, TIMER_ANIM, ms, NULL) != 0;
}
static void go_page(int p);
/* One step: ease the values, finish a launch, draw, and stop when everything has settled. */
static void anim_frame(void) {
    double t = now_s();
    float dt = (float)clampf((float)(t - g_anim_last), 0.f, .1f);
    g_anim_last = t;
    g_anim_t = t;
    float k = 1.f - expf(-dt * 15.f);
    for (int i = 0; i <= NGAMES; i++) {
        g_ta[i].scale += (tile_scale_target(i) - g_ta[i].scale) * k;
        g_ta[i].lit += ((g_page == PAGE_HOME && g_sel == i ? 1.f : 0.f) - g_ta[i].lit) * k;
    }
    g_ring_phase += dt * (.12f + .55f * g_ta[NGAMES].lit);
    if (g_launch >= 0 && t - g_launch_t0 > .2) {
        int id = g_launch;
        g_launch = -1;
        go_page(id);
    }
    g_dirty = TRUE;
    InvalidateRect(g_wnd, NULL, FALSE);
    UINT ms = anim_moving() ? 15 : anim_ambient() ? 33 : 0;
    if (!ms) {
        KillTimer(g_wnd, TIMER_ANIM);
        g_anim_on = FALSE;
    } else if (ms != g_anim_ms) {
        g_anim_ms = ms;
        SetTimer(g_wnd, TIMER_ANIM, ms, NULL);
    }
}
/* Where the sweep of light is on a picked tile: once every 2.6 seconds, starting soon after it's picked. */
static float shine_at(int i, double t) {
    if (g_ta[i].lit < .3f) return -2.f;
    double s = fmod(t - g_ta[i].lit_since - .15, 2.6);
    if (t - g_ta[i].lit_since < .15 || s > .85) return -2.f;
    return (float)(-.5 + s / .85 * 2.0);
}

/* The boxed sections on a page's card (96-DPI units; x relative to the card's controls). */
typedef struct { int page; int y, h; const wchar_t *num, *label; } Section;
static const Section SECTIONS[] = {
    {0, 84, 112, L"1", L"Get the game files"},
    {0, 206, 210, L"2", L"Build it from your disc"},
    {0, 426, 86, L"3", L"Play"},
    {1, 96, 268, NULL, L"Host a server on this PC"},
    {1, 374, 118, NULL, L"Join a friend's server"},
    {2, 84, 246, NULL, L"Your mods"},
    {2, 340, 172, NULL, L"Dolphin"},
    {3, 84, 120, NULL, L"Look"},
    {3, 222, 72, NULL, L"Updates"},
    {3, 310, 106, NULL, L"Music"},
    {3, 430, 84, NULL, L"Tile art"},
};
static HFONT g_font_section;

/* One tile on the home screen as it is right now: where, how big, how see-through. */
typedef struct { float x, y, w, h, op; BOOL text; } TilePose;
static TilePose home_pose(int i, double t) {
    int bx = i < NGAMES ? tile_x(i) : (CLIENT_W - ONLINE_W) / 2, by = i < NGAMES ? TILE_Y : ONLINE_Y;
    int bw = i < NGAMES ? tile_w() : ONLINE_W, bh = i < NGAMES ? tile_h() : ONLINE_H;
    float in = intro_at(i, t);
    float s = g_ta[i].scale * (.9f + .1f * ease_out_back(in));
    float dy = i < NGAMES ? -(1.f - ease_out_cubic(in)) * 46.f : (1.f - ease_out_cubic(in)) * 34.f;
    float op = smooth(0.f, .45f, in);
    if (g_launch == i) { /* zooms toward you, fading, then its page opens */
        float l = (float)((t - g_launch_t0) / .2);
        s *= 1.f + .22f * ease_out_cubic(l);
        op *= 1.f - .55f * clampf(l, 0, 1);
    }
    TilePose p;
    p.w = fs(1) * bw * s;
    p.h = fs(1) * bh * s;
    p.x = fs(1) * (bx + bw / 2.f) - p.w / 2;
    p.y = fs(1) * (by + bh / 2.f + dy) - p.h / 2;
    p.op = op;
    p.text = op > .6f;
    return p;
}

/* A channel: a rounded white frame (blue and glowing as lit goes to 1) around the game's picture, or the faint
   stripes of an empty one, with a little gloss over the top. who: a game, -1 Play online, -3 empty. */
static void draw_channel_rows(const void* a, int y0, int y1) {
    const Shape* q_ = a;
    Canvas* c = q_->c;
    float x = q_->x, y = q_->y, w = q_->w, h = q_->h;
    float lit = q_->lit, op = q_->op;
    int who = q_->who;
    const uint32_t* inside = q_->inside;
    float r = fs(14.f), frame = fs(3.f), pad = fs(14.f), cx = x + w / 2, cy = y + h / 2;
    int iw = (int)(w - 2 * frame), ih = (int)(h - 2 * frame), ix = (int)(x + frame), iy = (int)(y + frame);
    Col edge = mixc(rgb(184, 186, 190), rgb(30, 160, 238), lit);
    float glow = lit * (.55f + .2f * sinf((float)g_anim_t * 4.5f));
    for (int py = y0; py < y1; py++) {
        for (int px = (int)(x - pad); px < (int)(x + w + pad); px++) {
            if (px < -c->ox || px >= c->w - c->ox) continue;
            float fx = px + .5f - cx, fy = py + .5f - cy, d = sd_round_box(fx, fy, w / 2, h / 2, r);
            put(c, px, py, BLACK, op * .12f * (1.f - smooth(-fs(1.f), fs(7.f), sd_round_box(fx, fy - fs(3.f), w / 2, h / 2, r))));
            if (glow > 0 && d > 0) put(c, px, py, rgb(40, 180, 245), op * glow * (1.f - smooth(0.f, fs(10.f), d)));
            float cov = clampf(.5f - d, 0, 1) * op;
            if (cov <= 0) continue;
            float in = -d, u = (px + .5f - ix) / iw, v = (py + .5f - iy) / ih;
            Col k;
            if (who == -3) { /* empty: white with faint lines, as an empty channel has */
                float line = ((py - iy) % (int)fmaxf(fs(3.f), 2.f)) == 0 ? 7.f : 0.f;
                float l = 250.f - 10.f * v - line;
                k = rgb(l, l, l + 1.f);
            } else if (inside && px >= ix && py >= iy && px < ix + iw && py < iy + ih) {
                uint32_t q = inside[(py - iy) * iw + (px - ix)];
                k = rgb((float)((q >> 16) & 255), (float)((q >> 8) & 255), (float)(q & 255));
            } else {
                k = tile_pixel(who, clampf(u, 0, 1), clampf(v, 0, 1), (float)iw / ih, 1.f / ih);
            }
            k = mixc(k, WHITE, .16f * (1.f - smooth(0.f, .5f, v))); /* gloss */
            Col border = mixc(edge, WHITE, clampf((in - 1.f) / frame, 0, 1) * (1.f - lit) * .6f);
            put(c, px, py, mixc(border, k, clampf(in - frame + .5f, 0, 1)), cov);
        }
    }
}
static void draw_channel(Canvas* c, float x, float y, float w, float h, int who, float lit, float op) {
    if (op <= .01f) return;
    x = roundf(x); y = roundf(y); w = roundf(w); h = roundf(h);
    float frame = fs(3.f), pad = fs(14.f);
    Shape s = {.c = c, .x = x, .y = y, .w = w, .h = h, .who = who, .lit = lit, .op = op};
    s.inside = who >= 0 ? tile_inside(who, (int)(w - 2 * frame), (int)(h - 2 * frame)) : NULL;
    int y0 = (int)(y - pad), y1 = (int)ceilf(y + h + pad);
    if (y0 < -c->oy) y0 = -c->oy;
    if (y1 > c->h - c->oy) y1 = c->h - c->oy;
    par_rows(draw_channel_rows, &s, y0, y1);
}

/* The bar along the bottom: a pale panel whose top rises into a round pod at each end, as the Wii Menu's does. */
static float bar_sd(float px, float py) {
    float flat = fs(BAR_TOP) - py;
    float a = hypotf(px - fs(POD_LX), py - fs(POD_Y)) - fs(POD_R), b = hypotf(px - fs(POD_RX), py - fs(POD_Y)) - fs(POD_R);
    return fminf(flat, fminf(a, b));
}
static void bar_rows(const void* a, int y0, int y1) { /* as wide as the screen, and down to its bottom */
    Canvas* c = (Canvas*)a;
    int bottom = c->h - c->oy;
    for (int py = y0; py < y1; py++)
        for (int px = -c->ox; px < c->w - c->ox; px++) {
            float d = bar_sd(px + .5f, py + .5f);
            if (d > 0) { put(c, px, py, BLACK, .10f * (1.f - smooth(0.f, fs(8.f), d))); continue; }
            float v = (py - fs(BAR_TOP - 20)) / (bottom - fs(BAR_TOP - 20));
            Col k = mixc(rgb(244, 246, 248), rgb(214, 220, 226), v);
            k = mixc(rgb(150, 182, 206), k, clampf(-d - fs(2.f) + .5f, 0, 1)); /* the blue-grey edge */
            k = mixc(k, WHITE, .5f * clampf(1.f - (-d - fs(2.f)) / fs(4.f), 0, 1) * (-d > fs(2.f))); /* light under it */
            put(c, px, py, k, clampf(.5f - d, 0, 1));
        }
}
static void draw_bar(Canvas* c) { par_rows(bar_rows, c, (int)fs(POD_Y - POD_R - 12), c->h - c->oy); }
static void draw_pod_button(Canvas* c, int cx, int cy, BOOL hot) {
    draw_shape(c, fs(cx - 38), fs(cy - 38), fs(76), fs(76), fs(38), WHITE, rgb(226, 228, 232), hot ? rgb(30, 160, 238) : rgb(160, 170, 180),
               fs(hot ? 3.f : 2.f), .14f);
}

static void draw_mini_buttons(Canvas* c) {
    for (int id = HIT_FULL; id <= (g_full ? HIT_QUIT : HIT_FULL); id++) {
        int x, y, r;
        mini_button(id, &x, &y, &r);
        BOOL hot = g_hover == id;
        Col k = hot ? rgb(20, 130, 210) : rgb(96, 104, 114);
        draw_shape(c, fs(x - r), fs(y - r), fs(2 * r), fs(2 * r), fs(r), WHITE, rgb(226, 228, 232), hot ? rgb(30, 160, 238) : rgb(160, 170, 180), fs(1.6f), .14f);
        float u = r * .42f, v = r * .12f, pen = r * .065f;
        if (id == HIT_QUIT) {
            u *= .85f;
            fill_capsule(c, fs(x - u), fs(y - u), fs(x + u), fs(y + u), fs(pen * 1.2f), k);
            fill_capsule(c, fs(x + u), fs(y - u), fs(x - u), fs(y + u), fs(pen * 1.2f), k);
            continue;
        }
        for (int q = 0; q < 4; q++) { /* a screen's corners, pointing out; in, to leave */
            float sx = q & 1 ? 1.f : -1.f, sy = q & 2 ? 1.f : -1.f, at = g_full ? v * 1.6f : u, to = g_full ? u : v;
            fill_capsule(c, fs(x + sx * at), fs(y + sy * at), fs(x + sx * to), fs(y + sy * at), fs(pen), k);
            fill_capsule(c, fs(x + sx * at), fs(y + sy * at), fs(x + sx * at), fs(y + sy * to), fs(pen), k);
        }
    }
}
static const wchar_t* mini_text(void) { /* what the one under the pointer does */
    return g_hover == HIT_QUIT ? L"Close Recomp Hub" : g_hover != HIT_FULL ? NULL : g_full ? L"Leave full screen (F11 or Esc)" : L"Full screen (F11)";
}

static void render_channels(HDC dc, Canvas* c, double t) {
    int n = ch_items();
    /* the slots: the picked one last, on top as it grows */
    int order[CH_COLS * CH_ROWS], no = 0, sel_k = -1;
    for (int k = 0; k < CH_COLS * CH_ROWS; k++) {
        int id = k < n ? ch_item_id(k) : -1;
        if (id >= 0 && (id == g_sel || id == g_launch)) { sel_k = k; continue; }
        order[no++] = k;
    }
    if (sel_k >= 0) order[no++] = sel_k;
    /* Once they've dropped in, the channels at rest and the bar are drawn once and kept: a frame is then that picture
       and whatever moves. Those with a drawn title stay out, as text goes on every frame. */
    static uint32_t* layer;
    static unsigned layer_slots;
    unsigned rest = 0;
    if (t - g_intro_t0 > g_intro_len + CH_COLS * CH_ROWS * .03)
        for (int k = 0; k < CH_COLS * CH_ROWS; k++) {
            int id = k < n ? ch_item_id(k) : -1;
            if (id < 0 || (id < NGAMES && k != sel_k && g_pic[id].px && fabsf(g_ta[id].scale - 1.f) <= .002f && g_ta[id].lit <= .004f)) rest |= 1u << k;
        }
    size_t bytes = (size_t)c->w * c->h * 4;
    if (rest && (!g_layer_ok || layer_slots != rest)) {
        if (!g_layer_ok) { free(layer); layer = malloc(bytes); }
        if (layer) {
            Canvas l = *c;
            l.px = layer;
            if (g_bg) memcpy(layer, g_bg, bytes); else draw_stripes(&l);
            for (int k = 0; k < CH_COLS * CH_ROWS; k++)
                if (rest >> k & 1) draw_channel(&l, fs(ch_x(k)), fs(ch_y(k)), fs(CH_W), fs(CH_H), k < n ? ch_item_id(k) : -3, 0.f, 1.f);
            draw_bar(&l);
            g_layer_ok = TRUE;
            layer_slots = rest;
        }
    }
    if (rest && !layer) rest = 0;
    if (rest) memcpy(c->px, layer, bytes);
    else if (g_bg) memcpy(c->px, g_bg, bytes);
    else draw_stripes(c);
    for (int q = 0; q < no; q++) {
        int k = order[q], id = k < n ? ch_item_id(k) : -1;
        if (rest >> k & 1) continue;
        float in = (float)((t - g_intro_t0 - k * .03) / g_intro_len), op = smooth(0.f, .5f, in);
        float s = (.94f + .06f * ease_out_back(in)) * (id >= 0 ? g_ta[id].scale : 1.f);
        if (g_launch == id && id >= 0) {
            float l = (float)((t - g_launch_t0) / .2);
            s *= 1.f + .18f * ease_out_cubic(l);
            op *= 1.f - .5f * clampf(l, 0, 1);
        }
        float w = fs(CH_W) * s, h = fs(CH_H) * s, x = fs(ch_x(k) + CH_W / 2.f) - w / 2, y = fs(ch_y(k) + CH_H / 2.f) - h / 2;
        int who = id < 0 ? -3 : id == HIT_ONLINE ? -1 : id;
        draw_channel(c, x, y, w, h, who, id >= 0 ? g_ta[id].lit : 0.f, op);
        if (op > .6f && id >= 0 && (who < 0 || !g_pic[who].px)) {
            GdiFlush();
            if (who == -1) {
                text_in(dc, L"Play online", (int)x + S(2), (int)(y + h / 2) - S(22) + S(2), (int)w, S(30), g_font_pill, art_shadow(ART_ONLINE), DT_CENTER | DT_SINGLELINE);
                text_in(dc, L"Play online", (int)x, (int)(y + h / 2) - S(22), (int)w, S(30), g_font_pill, RGB(255, 255, 255), DT_CENTER | DT_SINGLELINE);
                text_in(dc, g_note[NGAMES], (int)x, (int)(y + h / 2) + S(8), (int)w, S(18), g_font_small, RGB(226, 255, 240), DT_CENTER | DT_SINGLELINE);
            } else {
                tile_title(dc, GAMES[who].title, (int)(x + w * .08f), (int)(y + h * .1f), (int)(w * .84f), (int)(h * .8f), (int)(S(26) * s), art_shadow(game_art(who)));
            }
            GdiFlush();
        }
    }
    if (!rest) draw_bar(c);
    BOOL mon = music_on();
    draw_mini_buttons(c);
    draw_pod_button(c, POD_LX, POD_Y, g_hover == HIT_OPTIONS);
    draw_pod_button(c, POD_RX, POD_Y, g_hover == HIT_MUSIC);
    /* the Options button's mark: four little squares, the hub's channels */
    for (int k = 0; k < 4; k++)
        draw_shape(c, fs(POD_LX - 15 + (k % 2) * 16), fs(POD_Y - 15 + (k / 2) * 16), fs(13), fs(13), fs(3.5f),
                   g_hover == HIT_OPTIONS ? rgb(40, 160, 236) : rgb(120, 128, 138), g_hover == HIT_OPTIONS ? rgb(20, 130, 210) : rgb(96, 104, 114),
                   rgb(0, 0, 0), 0, 0);
    GdiFlush();
    text_in(dc, L"\x266A", S(POD_RX - 38), S(POD_Y - 38) - S(1), S(76), S(76), g_font_sym, mon && g_nsongs ? RGB(70, 76, 84) : RGB(160, 164, 170),
            DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    GdiFlush();
    if (!mon || !g_nsongs) fill_capsule(c, fs(POD_RX - 11), fs(POD_Y - 11), fs(POD_RX + 11), fs(POD_Y + 11), fs(1.8f), rgb(196, 56, 56));
    /* the time and date, in the middle of the bar */
    SYSTEMTIME now;
    GetLocalTime(&now);
    static const wchar_t* days[] = {L"Sun", L"Mon", L"Tue", L"Wed", L"Thu", L"Fri", L"Sat"};
    wchar_t clock[32], date[32];
    _snwprintf(clock, 32, L"%d:%02d %s", now.wHour % 12 ? now.wHour % 12 : 12, now.wMinute, now.wHour < 12 ? L"AM" : L"PM");
    _snwprintf(date, 32, L"%s %d/%d", days[now.wDayOfWeek % 7], now.wMonth, now.wDay);
    text_in(dc, clock, 0, S(450) + S(1), S(CLIENT_W), S(48), g_font_clock, RGB(255, 255, 255), DT_CENTER | DT_SINGLELINE);
    text_in(dc, clock, 0, S(450), S(CLIENT_W), S(48), g_font_clock, RGB(128, 132, 138), DT_CENTER | DT_SINGLELINE);
    text_in(dc, date, 0, S(496), S(CLIENT_W), S(26), g_font_date, RGB(118, 124, 132), DT_CENTER | DT_SINGLELINE);
    /* the picked channel's name and how it stands, just above the bar */
    if (g_sel >= 0 && g_sel <= NGAMES) {
        wchar_t cap[300];
        _snwprintf(cap, 300, L"%s  \x00B7  %s", g_sel < NGAMES ? GAMES[g_sel].title : L"Play online", g_note[g_sel]);
        text_in(dc, cap, 0, S(CH_Y0 + CH_ROWS * (CH_H + CH_GAP) + 2), S(CLIENT_W), S(24), g_font, g_sel < NGAMES && g_note_hot[g_sel] ? RGB(0, 103, 192) : RGB(80, 86, 94),
                DT_CENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    } else if (mini_text()) {
        text_in(dc, mini_text(), 0, S(CH_Y0 + CH_ROWS * (CH_H + CH_GAP) + 2), S(CLIENT_W), S(24), g_font, RGB(80, 86, 94), DT_CENTER | DT_SINGLELINE);
    }
}

/* The home screen's page turns: a round-ended arrow button each side while there's a page that way, and a dot per
   page under the tiles, the one showing filled. */
static void draw_page_turns(Canvas* c) {
    if (HOME_PAGES < 2) return;
    for (int side = 0; side < 2; side++) {
        int hit = side ? HIT_NEXT : HIT_PREV;
        if (side ? g_home_page >= HOME_PAGES - 1 : g_home_page <= 0) continue;
        float x = (float)(side ? CLIENT_W - 14 - ARROW_W : 14), y = (float)arrow_y(), sink = g_pressed == hit && g_hover == hit ? 2.f : 0.f;
        BOOL hot = g_hover == hit;
        draw_shape(c, fs(x), fs(y + sink), fs(ARROW_W), fs(ARROW_H), fs(ARROW_W / 2), WHITE, rgb(226, 226, 226),
                   hot ? rgb(28, 160, 232) : rgb(120, 120, 120), fs(2), .2f);
        float cx = x + ARROW_W / 2.f, cy = y + ARROW_H / 2.f + sink, d = side ? 1.f : -1.f;
        Col k = hot ? rgb(20, 130, 210) : rgb(78, 78, 78);
        fill_triangle(c, fs(cx + 7 * d), fs(cy), fs(cx - 6 * d), fs(cy - 11), fs(cx - 6 * d), fs(cy + 11), k);
    }
    for (int p = 0; p < HOME_PAGES; p++) {
        BOOL now = p == g_home_page, hot = g_hover == HIT_DOT0 + p;
        draw_shape(c, fs(dot_x(p)), fs(DOTS_Y), fs(14), fs(14), fs(7), now ? rgb(40, 150, 230) : WHITE, now ? rgb(0, 106, 198) : rgb(230, 230, 230),
                   hot ? rgb(28, 160, 232) : now ? rgb(0, 96, 180) : rgb(150, 150, 150), fs(1.5f), 0);
    }
}

static void render(HDC dc, Canvas* c) {
    const COLORREF BLUE = RGB(0, 103, 192);
    double t = now_s();
    BOOL channels = g_page == PAGE_HOME && look_wii();
    if (channels) ; /* lays down its own background */
    else if (g_bg) memcpy(c->px, g_bg, (size_t)c->w * c->h * 4);
    else draw_stripes(c);
    SetBkMode(dc, TRANSPARENT);
    if (channels) {
        render_channels(dc, c, t);
    } else if (g_page == PAGE_HOME) {
        BOOL au = auto_update_on(), mon = music_on();
        /* the picked tile last, so it's on top as it grows */
        int order[NGAMES + 1], n = 0;
        for (int i = 0; i <= NGAMES; i++) if (i != g_sel && i != g_launch && (i == NGAMES || on_page(i))) order[n++] = i;
        if (g_sel >= 0 && g_sel != g_launch) order[n++] = g_sel;
        if (g_launch >= 0) order[n++] = g_launch;
        TilePose pose[NGAMES + 1];
        memset(pose, 0, sizeof pose);
        for (int k = 0; k < n; k++) {
            int i = order[k];
            pose[i] = home_pose(i, t);
            TilePose* p = &pose[i];
            float r = i < NGAMES ? fs(22.f) * p->w / S(tile_w()) : p->h / 2;
            draw_tile(c, p->x, p->y, p->w, p->h, r, i < NGAMES ? i : -1, g_ta[i].lit, shine_at(i, t), p->op);
            /* titles: drawn tiles only (a picture has its own), and the button's words */
            if (p->text && (i == NGAMES || !g_pic[i].px)) {
                GdiFlush();
                if (i == NGAMES) {
                    int y = (int)(p->y + p->h / 2) - S(24);
                    text_in(dc, L"Play online", (int)p->x + S(2), y + S(2), (int)p->w, S(30), g_font_pill, art_shadow(ART_ONLINE), DT_CENTER | DT_SINGLELINE);
                    text_in(dc, L"Play online", (int)p->x, y, (int)p->w, S(30), g_font_pill, RGB(255, 255, 255), DT_CENTER | DT_SINGLELINE);
                    text_in(dc, g_note[NGAMES], (int)p->x, y + S(29), (int)p->w, S(18), g_font_small, RGB(226, 255, 240), DT_CENTER | DT_SINGLELINE);
                } else {
                    float s = p->w / S(tile_w());
                    tile_title(dc, GAMES[i].title, (int)(p->x + p->w * .09f), (int)(p->y + p->h * .08f), (int)(p->w * .82f), (int)(p->h * .84f),
                               (int)(S(34) * s), art_shadow(game_art(i)));
                }
                GdiFlush();
            }
        }
        draw_page_turns(c);
        draw_mini_buttons(c);
        /* "Keep games up to date": a rounded check box */
        draw_shape(c, fs(24), fs(487), fs(20), fs(20), fs(5), au ? rgb(30, 144, 230) : WHITE, au ? rgb(0, 104, 196) : rgb(236, 236, 236),
                   g_hover == HIT_AUTOUPDATE ? rgb(28, 160, 232) : rgb(130, 130, 130), fs(1.5f), 0);
        if (au) {
            fill_capsule(c, fs(29), fs(497), fs(33), fs(501.5f), fs(1.4f), WHITE);
            fill_capsule(c, fs(33), fs(501.5f), fs(39.5f), fs(492), fs(1.4f), WHITE);
        }
        draw_shape(c, fs(816), fs(474), fs(40), fs(40), fs(20), WHITE, rgb(226, 226, 226),
                   g_hover == HIT_MUSIC ? rgb(28, 160, 232) : rgb(120, 120, 120), fs(2), .18f);
        GdiFlush();
        text_in(dc, L"Which game would you like to play?", S(1), S(26) + S(1), S(CLIENT_W), S(48), g_font_heading, RGB(255, 255, 255), DT_CENTER | DT_SINGLELINE);
        text_in(dc, L"Which game would you like to play?", 0, S(26), S(CLIENT_W), S(48), g_font_heading, RGB(84, 84, 84), DT_CENTER | DT_SINGLELINE);
        for (int i = 0; i < NGAMES; i++)
            if (on_page(i) && pose[i].text)
                text_in(dc, g_note[i], S(tile_x(i) - 14), S(TILE_Y + tile_h() + 12), S(tile_w() + 28), S(22), g_font, g_note_hot[i] ? BLUE : RGB(88, 88, 88),
                        DT_CENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        if (mini_text()) text_in(dc, mini_text(), S(640), S(50), S(231), S(20), g_font_small, RGB(80, 86, 94), DT_RIGHT | DT_SINGLELINE);
        text_in(dc, L"Keep games up to date", S(52), S(484), S(230), S(26), g_font, RGB(56, 56, 56), DT_VCENTER | DT_SINGLELINE);
        text_in(dc, L"Open the Tile art folder", S(CLIENT_W / 2 - 100), S(496), S(200), S(20), g_font_link, BLUE, DT_CENTER | DT_SINGLELINE);
        text_in(dc, L"Options", S(CLIENT_W / 2 - 60), S(474), S(120), S(20), g_font_link, BLUE, DT_CENTER | DT_SINGLELINE);
        text_in(dc, g_nsongs ? (mon ? L"Music on" : L"Music off") : L"No music yet", S(560), S(474), S(246), S(22), g_font, RGB(66, 66, 66),
                DT_RIGHT | DT_SINGLELINE | DT_VCENTER);
        text_in(dc, L"Open the Music folder", S(560), S(496), S(246), S(20), g_font_link, BLUE, DT_RIGHT | DT_SINGLELINE);
        text_in(dc, L"\x266A", S(816), S(474) - S(1), S(40), S(40), g_font_sym, mon && g_nsongs ? RGB(48, 48, 48) : RGB(150, 150, 150),
                DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        GdiFlush(); /* GDI is done with the pixels; the slash goes over the note */
        if (!mon || !g_nsongs) fill_capsule(c, fs(827), fs(485), fs(845), fs(503), fs(1.6f), rgb(196, 56, 56));
    } else {
        BOOL hb = g_hover == HIT_BACK;
        int game = g_page < NGAMES ? g_page : g_page == PAGE_MODS ? g_mods_game : -1;
        int who = game >= 0 ? game : g_page == PAGE_OPTIONS ? -2 : -1;
        int art = game >= 0 ? game_art(game) : g_page == PAGE_OPTIONS ? ART_OTHER : ART_ONLINE;
        float in = ease_out_cubic((float)((t - g_page_t0) / .32)), dx = -(1.f - in) * fs(260.f); /* slides in from the left */
        draw_shape(c, fs(CARD_X), fs(8), fs(CARD_W), fs(512), fs(16), WHITE, WHITE, rgb(208, 208, 208), fs(1), .16f);
        draw_shape(c, fs(24) + dx, fs(18), fs(120), fs(44), fs(22), WHITE, rgb(224, 224, 224), hb ? rgb(28, 160, 232) : rgb(110, 110, 110), fs(2), .2f);
        fill_triangle(c, fs(44) + dx, fs(40), fs(57) + dx, fs(32), fs(57) + dx, fs(48), hb ? rgb(20, 130, 210) : rgb(78, 78, 78));
        draw_tile(c, fs(SIDE_X) + dx, fs(SIDE_Y), fs(SIDE_W), fs(SIDE_H), fs(20), who, 0.f, -2.f, 1.f);
        int kind = g_page < NGAMES ? 0 : g_page == PAGE_ONLINE ? 1 : g_page == PAGE_MODS ? 2 : 3, sx = CARD_X + 14, sw = CARD_W - 28;
        for (size_t n = 0; n < sizeof SECTIONS / sizeof *SECTIONS; n++) {
            const Section* q = &SECTIONS[n];
            if (q->page != kind) continue;
            draw_shape(c, fs(sx), fs(q->y), fs(sw), fs(q->h), fs(10), WHITE, WHITE, rgb(214, 219, 226), fs(1), 0);
            if (q->num) draw_shape(c, fs(sx + 10), fs(q->y + 5), fs(18), fs(18), fs(9), rgb(40, 150, 230), rgb(0, 106, 198), rgb(0, 96, 180), fs(1), 0);
        }
        GdiFlush();
        for (size_t n = 0; n < sizeof SECTIONS / sizeof *SECTIONS; n++) {
            const Section* q = &SECTIONS[n];
            if (q->page != kind) continue;
            if (q->num) text_in(dc, q->num, S(sx + 10), S(q->y + 5), S(18), S(18), g_font_small, RGB(255, 255, 255), DT_CENTER | DT_VCENTER | DT_SINGLELINE);
            text_in(dc, q->label, S(sx + (q->num ? 34 : 14)), S(q->y + 3), S(sw - 48), S(22), g_font_section, RGB(40, 52, 70), DT_VCENTER | DT_SINGLELINE);
        }
        int ox = (int)dx;
        text_in(dc, L"Back", S(66) + ox, S(18), S(72), S(44), g_font_pill, hb ? RGB(20, 120, 200) : RGB(60, 60, 60), DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        if (who < 0 || !g_pic[who].px)
            tile_title(dc, who >= 0 ? GAMES[who].title : who == -2 ? L"Options" : L"Play online", S(SIDE_X + 18) + ox, S(SIDE_Y + 12),
                       S(SIDE_W - 36), S(SIDE_H - 24), S(30), art_shadow(art));
        if (g_page <= PAGE_ONLINE)
            text_in(dc, g_note[g_page], S(12) + ox, S(SIDE_Y + SIDE_H + 14), S(248), S(64), g_font, g_note_hot[g_page] ? BLUE : RGB(76, 76, 76),
                    DT_CENTER | DT_WORDBREAK);
    }
    GdiFlush();
}

static void paint_window(HDC dc) {
    RECT rc;
    GetClientRect(g_wnd, &rc);
    int w = rc.right, h = rc.bottom;
    if (w <= 0 || h <= 0) return;
    if (!g_cache || g_cache_w != w || g_cache_h != h) {
        if (g_cache) DeleteObject(g_cache);
        BITMAPINFO bi = {{sizeof(BITMAPINFOHEADER), w, -h, 1, 32, BI_RGB, 0, 0, 0, 0, 0}};
        g_cache = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &g_cache_bits, NULL, 0);
        if (!g_cache) return;
        g_cache_w = w;
        g_cache_h = h;
        g_layer_ok = FALSE;
        free(g_bg);
        g_bg = malloc((size_t)w * h * 4);
        if (g_bg) {
            Canvas b = {w, h, g_bg, 0, 0};
            draw_stripes(&b);
        }
        g_dirty = TRUE;
    }
    HDC mem = CreateCompatibleDC(dc);
    HGDIOBJ old = SelectObject(mem, g_cache);
    if (g_dirty) {
        Canvas c = {w, h, g_cache_bits, g_ox, g_oy};
        GdiFlush();
        layout_hits();
        SetViewportOrgEx(mem, g_ox, g_oy, NULL); /* text draws from the same corner as the shapes */
        render(mem, &c);
        SetViewportOrgEx(mem, 0, 0, NULL);
        g_dirty = FALSE;
    }
    BitBlt(dc, 0, 0, w, h, mem, 0, 0, SRCCOPY);
    SelectObject(mem, old);
    DeleteDC(mem);
}

/* Shows another page of tiles: they drop in as when the hub opens, quicker. */
static void show_home_page(int page, BOOL play) {
    if (page < 0 || page >= HOME_PAGES || page == g_home_page) return;
    g_home_page = page;
    wchar_t v[8];
    _snwprintf(v, 8, L"%d", page);
    hub_set("home_page", v);
    g_pressed = -1;
    if (g_sel >= 0 && g_sel < NGAMES) set_sel(-1);
    if (play) play_click();
    start_intro(.34, .05);
    layout_hits();
    redraw();
}

static void go_page(int p) {
    BOOL from_home = g_page == PAGE_HOME;
    if (p == PAGE_HOME && g_page >= 0 && g_page < NGAMES) g_home_page = page_of(g_page); /* back to that game's page */
    g_page = p;
    g_hover = g_pressed = -1;
    set_sel(-1);
    g_launch = -1;
    if (p == PAGE_HOME) start_intro(.38, .05); /* back home: a quick drop-in */
    else if (from_home) g_page_t0 = now_s();
    layout_hits();
    refresh_page();
    if (p == PAGE_HOME) SetFocus(g_wnd);
}
static void activate(int id) {
    if (id >= 0 && id <= NGAMES) {
        if (g_page != PAGE_HOME || g_launch >= 0) return;
        play_click();
        set_sel(id);
        g_launch = id; /* the tile zooms, then anim_frame opens its page */
        g_launch_t0 = now_s();
        redraw();
    } else if (id == HIT_PREV || id == HIT_NEXT) {
        show_home_page(g_home_page + (id == HIT_NEXT ? 1 : -1), TRUE);
    } else if (id >= HIT_DOT0 && id < HIT_DOT0 + HOME_PAGES) {
        show_home_page(id - HIT_DOT0, TRUE);
    } else if (id == HIT_OPTIONS) {
        play_click();
        go_page(PAGE_OPTIONS);
    } else if (id == HIT_FULL) {
        set_full(!g_full);
    } else if (id == HIT_QUIT) {
        PostMessageW(g_wnd, WM_CLOSE, 0, 0);
    } else if (id == HIT_BACK) {
        go_back();
    } else if (id == HIT_AUTOUPDATE) {
        BOOL on = !auto_update_on();
        hub_set("auto_update", on ? L"1" : L"0");
        if (on) check_updates();
        redraw();
    } else if (id == HIT_ARTDIR) {
        wchar_t d[MAX_PATH];
        ensure_art_folder();
        art_dir(d);
        ShellExecuteW(g_wnd, NULL, d, NULL, NULL, SW_SHOWNORMAL);
    } else if (id == HIT_MUSIC || id == HIT_MUSICDIR) {
        wchar_t d[MAX_PATH];
        music_dir(d);
        g_nsongs = list_music(d, g_songs, 64);
        if (id == HIT_MUSICDIR || !g_nsongs) { /* nothing to play yet: show where songs go */
            ensure_music_folder();
            ShellExecuteW(g_wnd, NULL, d, NULL, NULL, SW_SHOWNORMAL);
        } else if (music_on() && g_music_open && !g_music_paused) {
            hub_set("music", L"0");
            music_pause();
        } else {
            hub_set("music", L"1");
            music_resume();
        }
        redraw();
    }
}
static void on_mouse_move(int x, int y) {
    if (!g_tracking) {
        TRACKMOUSEEVENT t = {sizeof t, TME_LEAVE, g_wnd, 0};
        g_tracking = TrackMouseEvent(&t);
    }
    int h = hit_at(x, y);
    if (h == g_hover) return;
    g_hover = h;
    if (g_page == PAGE_HOME && g_launch < 0) /* the pointer picks, as on the Wii */
        set_sel((look_wii() ? h >= 0 && h <= NGAMES : on_page(h) || h == HIT_ONLINE) ? h : -1);
    redraw();
}
static void on_mouse_leave(void) {
    g_tracking = FALSE;
    if (g_hover == -1) return;
    g_hover = -1;
    if (g_page == PAGE_HOME && g_launch < 0) set_sel(-1);
    redraw();
}
/* Arrow keys pick a tile on the home screen (Down: Play online), Enter or Space opens it. */
static BOOL home_key(WPARAM k) {
    if (g_page != PAGE_HOME) return FALSE;
    if (look_wii()) { /* arrows walk the channels, Enter opens one */
        int n = ch_items(), at = -1;
        for (int q = 0; q < n; q++)
            if (ch_item_id(q) == g_sel) at = q;
        if (k == VK_RETURN || k == VK_SPACE) {
            if (g_sel >= 0) activate(g_sel);
            return TRUE;
        }
        int step = k == VK_LEFT ? -1 : k == VK_RIGHT ? 1 : k == VK_UP ? -CH_COLS : k == VK_DOWN ? CH_COLS : 0;
        if (!step) return FALSE;
        int to = at < 0 ? 0 : at + step;
        if (to < 0 || to >= n) to = at < 0 ? 0 : at;
        set_sel(ch_item_id(to));
        redraw();
        return TRUE;
    }
    int s = g_sel;
    switch (k) {
    /* Left and right walk the tiles, onto the next page past the last one on this page. */
    case VK_LEFT:
    case VK_RIGHT: {
        int step = k == VK_RIGHT ? 1 : -1;
        if (s == HIT_ONLINE) return TRUE;
        if (!on_page(s)) s = on_page(g_last_tile) ? g_last_tile : g_home_page * PER_PAGE;
        else if (s + step >= 0 && s + step < NGAMES) s += step;
        if (!on_page(s)) show_home_page(page_of(s), FALSE);
        break;
    }
    case VK_PRIOR:
    case VK_NEXT:
        show_home_page(g_home_page + (k == VK_NEXT ? 1 : -1), TRUE);
        return TRUE;
    case VK_DOWN: s = HIT_ONLINE; break;
    case VK_UP: s = on_page(g_last_tile) ? g_last_tile : g_home_page * PER_PAGE; break;
    case VK_RETURN:
    case VK_SPACE:
        if (s >= 0) activate(s);
        return TRUE;
    default: return FALSE;
    }
    set_sel(s);
    redraw();
    return TRUE;
}

/* ---- fetching box art ---- */
#define WM_COVERS_FETCHED (WM_APP + 20)
static volatile LONG g_cover_fetching;
static BOOL g_cover_tried[NGAMES];
static BOOL is_png(const wchar_t* path) {
    char* b = NULL;
    DWORD n = 0;
    b = read_file(path, &n);
    BOOL ok = b && n > 8 && !memcmp(b, "\x89PNG\r\n\x1a\n", 8);
    free(b);
    return ok;
}
/* Downloads the box art of each game that has neither a picture of the player's nor a cover yet. Returns how many
   it got. Runs on its own thread; tells the window when it got any. */
static int fetch_covers_now(void) {
    int got = 0;
    for (int i = 0; i < NGAMES; i++) {
        wchar_t path[MAX_PATH], part[MAX_PATH], url[128];
        if (!game_id(i) || g_pic_own[i] || g_cover_tried[i]) continue;
        cover_path(i, path);
        if (file_exists(path)) continue;
        g_cover_tried[i] = TRUE; /* once per run, even if GameTDB can't be reached */
        wchar_t dir[MAX_PATH];
        wcscpy(dir, path);
        *wcsrchr(dir, L'\\') = 0;
        CreateDirectoryW(dir, NULL);
        _snwprintf(part, MAX_PATH, L"%s.part", path);
        _snwprintf(url, 128, L"https://art.gametdb.com/wii/cover/US/%s.png", game_id(i));
        HANDLE f = CreateFileW(part, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
        if (f == INVALID_HANDLE_VALUE) continue;
        int status = http_get(url, L"image/png", f, NULL, NULL);
        CloseHandle(f);
        if (status == 200 && is_png(part) && MoveFileExW(part, path, MOVEFILE_REPLACE_EXISTING)) got++;
        else DeleteFileW(part);
    }
    return got;
}
static DWORD WINAPI fetch_covers_job(LPVOID arg) {
    (void)arg;
    if (fetch_covers_now() && g_wnd) PostMessageW(g_wnd, WM_COVERS_FETCHED, 0, 0);
    InterlockedExchange(&g_cover_fetching, 0);
    return 0;
}
static void fetch_covers(void) {
    if (InterlockedCompareExchange(&g_cover_fetching, 1, 0)) return;
    HANDLE t = CreateThread(NULL, 0, fetch_covers_job, NULL, 0, NULL);
    if (t) CloseHandle(t);
    else InterlockedExchange(&g_cover_fetching, 0);
}
