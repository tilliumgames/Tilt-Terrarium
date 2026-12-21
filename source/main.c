// Tilt Terrarium - a tiny living world for the Nintendo 3DS
// libctru + citro2d. Tilt the console to peek around, use the 3D slider for depth.

#include <3ds.h>
#include <citro2d.h>
#include <malloc.h>
#include <math.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

#define SCR_W 400.0f
#define SCR_H 240.0f
#define NCELL 100
#define CELLW 4.0f
#define MAXC 12
#define MAXP 40
#define MAXPART 64

#define STEREO_PX 7.0f   // max eye separation per depth unit
#define TILT_PX   18.0f  // max parallax shift from tilting
#define TILT_SIGN 1.0f   // set to -1.0f if the parallax feels inverted on your console

#define SAVE_DIR  "sdmc:/3ds/TiltTerrarium"
#define SAVE_PATH SAVE_DIR "/save.bin"
#define SAVE_MAGIC 0x54545252u

enum { ST_IDLE, ST_WALK, ST_SLEEP, ST_CURIOUS, ST_SCARED };
enum { TOOL_RAISE, TOOL_DIG, TOOL_PLANT, TOOL_CRITTER, TOOL_COUNT };

typedef struct { float hue, size, speed; u8 feature, pattern, legs, pad; } Genome;
typedef struct {
    bool alive; int state; int dir;
    float x, energy, age, stateT, hop, hopT, eatCd;
    Genome g;
} Critter;
typedef struct { bool alive; u8 kind; float x, growth, phase, tint, seedT; } Plant;
typedef struct { bool alive; u8 type; float x, y, vx, vy, life; } Particle;
typedef struct {
    u32 magic, version; s64 savedAt;
    float ground[NCELL + 1];
    Critter crit[MAXC];
    Plant plant[MAXP];
} SaveData;

typedef struct { bool touching; float touchX; bool shake; } Input;

// ---------------------------------------------------------------- globals
static float    ground[NCELL + 1];
static Critter  crit[MAXC];
static Plant    plant[MAXP];
static Particle part[MAXPART];

static float gTime = 0, gNight = 0, gSlider = 0, gTiltX = 0, gTiltY = 0, gWind = 0;
static float gIdle = 0, gBreedCd = 10, gMsgT = 0, gNeutralY = 0, gSaveT = 0;
static bool  gNeutralSet = false;
static int   gEye = 0;          // -1 left eye, +1 right eye
static int   gTool = TOOL_RAISE, gPlantKind = 0, gTimeMode = 0;
static char  gMsg[96] = "";
static float OX = 0, OY = 0;    // current layer offset

static C2D_TextBuf dynBuf;

static u8*  micBuf = NULL;
static u32  micDataSize = 0;
static bool micOK = false;

static const char* toolNames[TOOL_COUNT] = { "Raise", "Dig", "Plant", "Critter" };
static const char* plantNames[3] = { "Flower", "Tree", "Shroom" };

// ---------------------------------------------------------------- helpers
static float frand(void) { return rand() / (float)RAND_MAX; }
static float clampf(float v, float a, float b) { return v < a ? a : (v > b ? b : v); }
static float lerpf(float a, float b, float t) { return a + (b - a) * t; }
static u32 rgba(int r, int g, int b, int a) { return C2D_Color32((u8)r, (u8)g, (u8)b, (u8)a); }
static float hash1(int n) {
    unsigned x = (unsigned)n * 747796405u + 2891336453u;
    x = ((x >> ((x >> 28) + 4)) ^ x) * 277803737u;
    x = (x >> 22) ^ x;
    return (x & 0xFFFF) / 65535.0f;
}
static u32 hsv(float h, float s, float v, int a) {
    h = h - floorf(h);
    int i = (int)(h * 6); float f = h * 6 - i;
    float p = v * (1 - s), q = v * (1 - f * s), t = v * (1 - (1 - f) * s), r, g, b;
    switch (i % 6) {
        case 0: r = v; g = t; b = p; break;
        case 1: r = q; g = v; b = p; break;
        case 2: r = p; g = v; b = t; break;
        case 3: r = p; g = q; b = v; break;
        case 4: r = t; g = p; b = v; break;
        default: r = v; g = p; b = q; break;
    }
    return rgba((int)(r * 255), (int)(g * 255), (int)(b * 255), a);
}

// drawing wrappers that apply the current layer offset
static void rectS(float x, float y, float w, float h, u32 c) { C2D_DrawRectSolid(x + OX, y + OY, 0, w, h, c); }
static void circS(float x, float y, float r, u32 c) { C2D_DrawCircleSolid(x + OX, y + OY, 0, r, c); }
static void ellS(float cx, float cy, float rx, float ry, u32 c) { C2D_DrawEllipseSolid(cx - rx + OX, cy - ry + OY, 0, rx * 2, ry * 2, c); }
static void triS(float x0, float y0, float x1, float y1, float x2, float y2, u32 c) {
    C2D_DrawTriangle(x0 + OX, y0 + OY, c, x1 + OX, y1 + OY, c, x2 + OX, y2 + OY, c, 0);
}
static void lineS(float x0, float y0, float x1, float y1, float th, u32 c) {
    C2D_DrawLine(x0 + OX, y0 + OY, c, x1 + OX, y1 + OY, c, th, 0);
}
static void txt(const char* s, float x, float y, float sc, u32 col) {
    C2D_Text t;
    C2D_TextParse(&t, dynBuf, s);
    C2D_TextOptimize(&t);
    C2D_DrawText(&t, C2D_WithColor, x, y, 0, sc, sc, col);
}
static void layer(float dz) {
    OX = -gEye * gSlider * dz * STEREO_PX + gTiltX * dz * TILT_PX * TILT_SIGN;
    OY = gTiltY * dz * TILT_PX * 0.5f * TILT_SIGN;
}

static float groundAt(float x) {
    x = clampf(x, 0, SCR_W - 0.01f);
    float f = x / CELLW; int i = (int)f; float t = f - i;
    return ground[i] * (1 - t) + ground[i + 1] * t;
}

// ---------------------------------------------------------------- world setup
static Genome randGenome(void) {
    Genome g;
    g.hue = frand(); g.size = 0.8f + frand() * 0.7f; g.speed = 0.7f + frand() * 0.8f;
    g.feature = rand() % 3; g.pattern = rand() % 3; g.legs = (rand() & 1) ? 4 : 2; g.pad = 0;
    return g;
}
static Genome mixGenome(Genome a, Genome b) {
    Genome g;
    g.hue = ((rand() & 1) ? a.hue : b.hue) + (frand() - 0.5f) * 0.08f;
    g.hue -= floorf(g.hue);
    g.size = clampf((a.size + b.size) * 0.5f + (frand() - 0.5f) * 0.2f, 0.7f, 1.6f);
    g.speed = clampf((a.speed + b.speed) * 0.5f + (frand() - 0.5f) * 0.2f, 0.6f, 1.6f);
    g.feature = (rand() & 1) ? a.feature : b.feature;
    g.pattern = (rand() & 1) ? a.pattern : b.pattern;
    g.legs = (rand() & 1) ? a.legs : b.legs; g.pad = 0;
    if (rand() % 20 == 0) g.feature = rand() % 3;      // rare mutation
    if (rand() % 20 == 0) g.hue = frand();
    return g;
}
static void spawnPart(int type, float x, float y, float vx, float vy, float life) {
    for (int i = 0; i < MAXPART; i++) if (!part[i].alive) {
        part[i] = (Particle){ true, (u8)type, x, y, vx, vy, life };
        return;
    }
}
static int spawnCritter(float x, Genome g, float energy) {
    for (int i = 0; i < MAXC; i++) if (!crit[i].alive) {
        memset(&crit[i], 0, sizeof(Critter));
        crit[i].alive = true; crit[i].x = clampf(x, 16, SCR_W - 16); crit[i].g = g;
        crit[i].energy = energy; crit[i].dir = (rand() & 1) ? 1 : -1; crit[i].state = ST_IDLE;
        crit[i].stateT = 1 + frand() * 2;
        return i;
    }
    return -1;
}
static int spawnPlant(float x, int kind, float growth) {
    for (int i = 0; i < MAXP; i++) if (!plant[i].alive) {
        plant[i] = (Plant){ true, (u8)kind, clampf(x, 10, SCR_W - 10), growth, frand() * 6.28f, frand(), 30 + frand() * 40 };
        return i;
    }
    return -1;
}
static int countPlants(void) { int n = 0; for (int i = 0; i < MAXP; i++) n += plant[i].alive; return n; }
static int countCritters(void) { int n = 0; for (int i = 0; i < MAXC; i++) n += crit[i].alive; return n; }

static void newWorld(void) {
    memset(crit, 0, sizeof(crit)); memset(plant, 0, sizeof(plant)); memset(part, 0, sizeof(part));
    for (int i = 0; i <= NCELL; i++) ground[i] = 165 + 14 * sinf(i * 0.13f) + 8 * sinf(i * 0.37f + 1);
    spawnCritter(120, randGenome(), 0.8f);
    spawnCritter(280, randGenome(), 0.8f);
    for (int i = 0; i < 7; i++) spawnPlant(30 + frand() * 340, rand() % 3, 0.5f + frand() * 0.5f);
}

// ---------------------------------------------------------------- save / load
static void saveWorld(void) {
    mkdir("sdmc:/3ds", 0777); mkdir(SAVE_DIR, 0777);
    static SaveData sd;
    sd.magic = SAVE_MAGIC; sd.version = 1; sd.savedAt = (s64)time(NULL);
    memcpy(sd.ground, ground, sizeof(ground)); memcpy(sd.crit, crit, sizeof(crit)); memcpy(sd.plant, plant, sizeof(plant));
    FILE* f = fopen(SAVE_PATH, "wb");
    if (f) { fwrite(&sd, sizeof(sd), 1, f); fclose(f); }
}
static bool loadWorld(void) {
    static SaveData sd;
    FILE* f = fopen(SAVE_PATH, "rb");
    if (!f) return false;
    size_t n = fread(&sd, sizeof(sd), 1, f); fclose(f);
    if (n != 1 || sd.magic != SAVE_MAGIC || sd.version != 1) return false;
    memcpy(ground, sd.ground, sizeof(ground)); memcpy(crit, sd.crit, sizeof(crit)); memcpy(plant, sd.plant, sizeof(plant));
    memset(part, 0, sizeof(part));

    // catch-up for time spent away (the 3DS can't simulate with the lid closed, so we fast-forward)
    float away = (float)((s64)time(NULL) - sd.savedAt);
    if (away < 0) away = 0;
    away = clampf(away, 0, 7 * 86400.0f);
    if (away > 120) {
        int newC = 0, newP = 0, c0 = countCritters(), p0 = countPlants();
        for (int i = 0; i < MAXP; i++) if (plant[i].alive) plant[i].growth = clampf(plant[i].growth + away / 90.0f, 0, 1);
        for (int i = 0; i < MAXC; i++) if (crit[i].alive) crit[i].energy = clampf(crit[i].energy - away / 40000.0f, 0.4f, 1);
        int seeds = (int)clampf(away / 900.0f, 0, 10);
        for (int k = 0; k < seeds && countPlants() < MAXP; k++) { spawnPlant(20 + frand() * 360, rand() % 3, 0.6f + frand() * 0.4f); }
        int births = (int)clampf(away / 7200.0f, 0, 3);
        for (int k = 0; k < births && countCritters() >= 2 && countCritters() < MAXC; k++) {
            int a = -1, b = -1;
            for (int i = 0; i < MAXC; i++) if (crit[i].alive) { if (a < 0) a = i; else if (b < 0 && rand() % 2) b = i; }
            if (b < 0) for (int i = a + 1; i < MAXC; i++) if (crit[i].alive) { b = i; break; }
            if (a >= 0 && b >= 0) spawnCritter(20 + frand() * 360, mixGenome(crit[a].g, crit[b].g), 0.7f);
        }
        newC = countCritters() - c0; newP = countPlants() - p0;
        int mins = (int)(away / 60);
        if (mins < 120) snprintf(gMsg, sizeof(gMsg), "Welcome back! %d min away: +%d critters, +%d plants", mins, newC, newP);
        else snprintf(gMsg, sizeof(gMsg), "Welcome back! %d h away: +%d critters, +%d plants", mins / 60, newC, newP);
        gMsgT = 7;
    }
    return true;
}

// ---------------------------------------------------------------- microphone (blow for wind)
static void micStart(void) {
    micBuf = memalign(0x1000, 0x30000);
    if (!micBuf) return;
    if (R_FAILED(micInit(micBuf, 0x30000))) { free(micBuf); micBuf = NULL; return; }
    micDataSize = micGetSampleDataSize();
    if (R_FAILED(MICU_StartSampling(MICU_ENCODING_PCM16_SIGNED, MICU_SAMPLE_RATE_16360, 0, micDataSize, true))) {
        micExit(); free(micBuf); micBuf = NULL; return;
    }
    micOK = true;
}
static void micStop(void) {
    if (micOK) { MICU_StopSampling(); micExit(); }
    if (micBuf) free(micBuf);
    micOK = false; micBuf = NULL;
}
static float micLevel(void) {
    if (!micOK) return 0;
    int nsamp = (int)(micDataSize / 2);
    if (nsamp < 512) return 0;
    int pos = (int)(micGetLastSampleOffset() / 2);
    const s16* s = (const s16*)micBuf;
    float sum = 0; const int n = 256;
    for (int i = 0; i < n; i++) {
        int idx = pos - 1 - i;
        while (idx < 0) idx += nsamp;
        sum += (float)abs((int)s[idx % nsamp]);
    }
    return sum / n;
}

// ---------------------------------------------------------------- simulation
static float hourOfDay(void) {
    if (gTimeMode == 1) return 12.0f;
    if (gTimeMode == 2) return 19.8f;
    if (gTimeMode == 3) return 23.0f;
    time_t now = time(NULL); struct tm* lt = localtime(&now);
    return lt ? lt->tm_hour + lt->tm_min / 60.0f : 12.0f;
}
static float nightFromHour(float h) {
    if (h < 5 || h >= 21) return 1;
    if (h < 7) return 1 - (h - 5) / 2;
    if (h < 19) return 0;
    return (h - 19) / 2;
}

static void updateCritter(Critter* c, const Input* in, float dt) {
    c->age += dt; c->stateT -= dt; c->eatCd -= dt;
    c->energy = clampf(c->energy - dt * 0.0015f, 0.1f, 1.0f);

    if (in->shake) { c->state = ST_SCARED; c->stateT = 2.5f; c->dir = (rand() & 1) ? 1 : -1; }
    else if (c->state == ST_SCARED && c->stateT > 0) { /* keep running */ }
    else if (in->touching && fabsf(in->touchX - c->x) < 170.0f) { c->state = ST_CURIOUS; }
    else if (gIdle > 20.0f || (gNight > 0.7f && gIdle > 4.0f)) { c->state = ST_SLEEP; }
    else if (c->state == ST_SLEEP || c->state == ST_CURIOUS || c->state == ST_SCARED || c->stateT <= 0) {
        if (frand() < 0.55f) { c->state = ST_WALK; c->dir = (frand() < 0.5f) ? -1 : 1; } else c->state = ST_IDLE;
        c->stateT = 1.5f + frand() * 3.0f;
    }

    float ef = 0.5f + 0.5f * c->energy, spd = 0;
    switch (c->state) {
        case ST_WALK:   spd = 14.0f * c->g.speed * ef; break;
        case ST_SCARED: spd = 60.0f * c->g.speed; break;
        case ST_CURIOUS: {
            float dx = in->touchX - c->x;
            c->dir = dx < 0 ? -1 : 1;
            spd = fabsf(dx) > 16 ? 22.0f * c->g.speed * ef : 0;
        } break;
        default: break;
    }
    c->x += c->dir * spd * dt;
    if (c->x < 16) { c->x = 16; c->dir = 1; }
    if (c->x > SCR_W - 16) { c->x = SCR_W - 16; c->dir = -1; }

    if (spd > 0) { c->hopT += dt * (spd > 30 ? 14.0f : 8.0f); c->hop = fabsf(sinf(c->hopT)) * (spd > 30 ? 7.0f : 3.0f); }
    else c->hop *= 0.8f;

    // eat ripe plants
    if (c->state != ST_SLEEP && c->eatCd <= 0 && c->energy < 0.9f) {
        for (int i = 0; i < MAXP; i++) {
            Plant* p = &plant[i];
            if (p->alive && p->growth > 0.6f && fabsf(p->x - c->x) < 12.0f) {
                p->growth -= 0.35f; c->energy = clampf(c->energy + 0.25f, 0, 1); c->eatCd = 4.0f;
                for (int k = 0; k < 3; k++) spawnPart(2, p->x, groundAt(p->x) - 10, (frand() - 0.5f) * 30, -20 - frand() * 20, 0.7f);
                if (p->growth < 0.1f) p->alive = false;
                break;
            }
        }
    }
}

static void updateWorld(const Input* in, float dt) {
    gTime += dt;
    for (int i = 0; i < MAXC; i++) if (crit[i].alive) updateCritter(&crit[i], in, dt);

    // breeding
    gBreedCd -= dt;
    if (gBreedCd <= 0 && countCritters() < MAXC) {
        for (int i = 0; i < MAXC && gBreedCd <= 0; i++) for (int j = i + 1; j < MAXC; j++) {
            Critter *a = &crit[i], *b = &crit[j];
            if (a->alive && b->alive && a->state != ST_SLEEP && b->state != ST_SLEEP &&
                a->energy > 0.7f && b->energy > 0.7f && fabsf(a->x - b->x) < 16.0f) {
                float mx = (a->x + b->x) * 0.5f;
                if (spawnCritter(mx, mixGenome(a->g, b->g), 0.6f) >= 0) {
                    a->energy -= 0.35f; b->energy -= 0.35f; gBreedCd = 20.0f;
                    for (int k = 0; k < 5; k++) spawnPart(0, mx, groundAt(mx) - 18, (frand() - 0.5f) * 40, -25 - frand() * 25, 1.4f);
                    break;
                }
            }
        }
        if (gBreedCd <= 0) gBreedCd = 2.0f;
    }

    // plants
    int np = countPlants();
    for (int i = 0; i < MAXP; i++) {
        Plant* p = &plant[i];
        if (!p->alive) continue;
        p->growth = clampf(p->growth + dt / 90.0f, 0, 1);
        p->phase += dt * (1.5f + gWind * 6.0f);
        if (p->growth >= 1.0f) {
            p->seedT -= dt;
            if (p->seedT <= 0) {
                p->seedT = 40 + frand() * 40;
                if (np < MAXP - 4) { float nx = p->x + (frand() - 0.5f) * 90; spawnPlant(nx, p->kind, 0.05f); np++; }
            }
        }
    }

    // wind from the microphone
    float target = clampf((micLevel() - 1200.0f) / 3500.0f, 0, 1);
    gWind += (target - gWind) * 0.12f;
    if (gWind > 0.25f && frand() < gWind * 0.5f)
        spawnPart(1, -5, 60 + frand() * 120, 70 + gWind * 150, (frand() - 0.5f) * 30, 4.0f);

    for (int i = 0; i < MAXPART; i++) {
        Particle* q = &part[i];
        if (!q->alive) continue;
        q->life -= dt; q->x += q->vx * dt; q->y += q->vy * dt;
        if (q->type == 1) q->vy += sinf(gTime * 4 + q->x * 0.1f) * 40 * dt; else if (q->type == 0) q->vy += 5 * dt;
        if (q->life <= 0 || q->x > SCR_W + 20) q->alive = false;
    }
}

static void editTerrain(float wx, float dir, float dt) {
    int c = (int)(wx / CELLW);
    for (int k = -5; k <= 5; k++) {
        int i = c + k; if (i < 0 || i > NCELL) continue;
        ground[i] = clampf(ground[i] - dir * 70.0f * dt * expf(-(float)(k * k) / 10.0f), 45, 228);
    }
    for (int k = -6; k <= 6; k++) {
        int i = c + k; if (i <= 0 || i >= NCELL) continue;
        ground[i] = ground[i] * 0.6f + (ground[i - 1] + ground[i + 1]) * 0.2f;
    }
}

// ---------------------------------------------------------------- drawing: sky etc.
static void skyColors(u32* top, u32* bot) {
    float n = gNight, warm = 1 - fabsf(2 * n - 1);
    float tr = lerpf(90, 14, n), tg = lerpf(170, 18, n), tb = lerpf(255, 60, n);
    float br = lerpf(190, 40, n), bg = lerpf(230, 40, n), bb = lerpf(255, 95, n);
    br = lerpf(br, 255, warm * 0.6f); bg = lerpf(bg, 150, warm * 0.6f); bb = lerpf(bb, 90, warm * 0.6f);
    *top = rgba((int)tr, (int)tg, (int)tb, 255); *bot = rgba((int)br, (int)bg, (int)bb, 255);
}

static float hillY(float x) { return 130 + 28 * sinf(x * 0.02f) + 14 * sinf(x * 0.053f + 2); }

static void drawCritter(const Critter* c) {
    const Genome* g = &c->g;
    float s = g->size, bw = 11 * s, bh = 8 * s, legL = 4 * s;
    float gy = groundAt(c->x), cx = c->x, cy = gy - legL - bh * 0.8f - c->hop;
    int d = c->dir;
    u32 body = hsv(g->hue, 0.65f, 0.95f, 255), dark = hsv(g->hue, 0.75f, 0.65f, 255), belly = hsv(g->hue, 0.25f, 1.0f, 255);
    u32 white = rgba(255, 255, 255, 255), ink = rgba(25, 20, 35, 255);

    // legs
    if (g->legs == 4) { for (int i = 0; i < 4; i++) rectS(cx - bw * 0.6f + i * bw * 0.4f - 1.2f, cy + bh * 0.4f, 2.6f, legL + bh * 0.6f + c->hop, dark); }
    else { rectS(cx - bw * 0.3f - 1.2f, cy + bh * 0.4f, 2.6f, legL + bh * 0.6f + c->hop, dark); rectS(cx + bw * 0.3f - 1.2f, cy + bh * 0.4f, 2.6f, legL + bh * 0.6f + c->hop, dark); }
    // tail + features
    circS(cx - d * bw * 0.95f, cy - bh * 0.1f, 2.6f * s, dark);
    if (g->feature == 0) { triS(cx + d * bw * 0.1f, cy - bh + 1, cx + d * bw * 0.35f, cy - bh * 1.7f, cx + d * bw * 0.5f, cy - bh + 1, dark); triS(cx + d * bw * 0.45f, cy - bh + 2, cx + d * bw * 0.7f, cy - bh * 1.7f, cx + d * bw * 0.85f, cy - bh + 3, dark); }
    else if (g->feature == 1) { lineS(cx + d * bw * 0.5f, cy - bh + 1, cx + d * bw * 0.7f, cy - bh * 1.8f, 1.5f, dark); circS(cx + d * bw * 0.7f, cy - bh * 1.8f, 2.2f, rgba(255, 230, 90, 255)); }
    else { triS(cx + d * bw * 0.45f, cy - bh + 1, cx + d * bw * 0.6f, cy - bh * 1.8f, cx + d * bw * 0.8f, cy - bh + 2, rgba(250, 240, 210, 255)); }
    // body
    ellS(cx, cy, bw, bh, body);
    ellS(cx + d * bw * 0.1f, cy + bh * 0.35f, bw * 0.7f, bh * 0.5f, belly);
    if (g->pattern == 1) { circS(cx - d * bw * 0.35f, cy - bh * 0.4f, 2.2f * s, dark); circS(cx - d * bw * 0.05f, cy - bh * 0.6f, 1.8f * s, dark); circS(cx - d * bw * 0.55f, cy - bh * 0.05f, 1.6f * s, dark); }
    else if (g->pattern == 2) { ellS(cx - d * bw * 0.4f, cy - bh * 0.2f, 1.3f, bh * 0.75f, dark); ellS(cx - d * bw * 0.05f, cy - bh * 0.25f, 1.3f, bh * 0.8f, dark); }
    // face
    float ex1 = cx + d * bw * 0.58f, ex2 = cx + d * bw * 0.2f, ey = cy - bh * 0.3f;
    if (c->state == ST_SLEEP) {
        lineS(ex1 - 2.2f, ey, ex1 + 2.2f, ey, 1.4f, ink); lineS(ex2 - 2.0f, ey, ex2 + 2.0f, ey, 1.4f, ink);
        float zb = sinf(gTime * 2 + c->x) * 2;
        txt("z", cx + d * bw * 0.6f + OX, cy - bh * 1.6f - 6 + zb + OY, 0.55f, rgba(255, 255, 255, 230));
        txt("Z", cx + d * bw * 0.9f + 5 + OX, cy - bh * 1.6f - 14 + zb + OY, 0.4f, rgba(255, 255, 255, 180));
    } else {
        float er = (c->state == ST_SCARED) ? 3.4f : 2.8f, pr = (c->state == ST_SCARED) ? 0.9f : 1.5f;
        float po = (c->state == ST_CURIOUS) ? d * 0.9f : d * 0.5f;
        circS(ex1, ey, er, white); circS(ex1 + po, ey, pr, ink);
        circS(ex2, ey, er * 0.8f, white); circS(ex2 + po, ey, pr * 0.8f, ink);
        if (c->state == ST_SCARED) circS(ex1 + d * 1.5f, cy + bh * 0.15f, 1.4f, ink);
        else if (c->energy < 0.3f) lineS(ex1 - 1.5f, cy + bh * 0.2f, ex1 + 2.5f, cy + bh * 0.1f, 1.0f, ink);
    }
}

static void drawPlant(const Plant* p) {
    float gy = groundAt(p->x), gr = p->growth;
    float sway = sinf(p->phase) * (1.0f + gWind * 7.0f) * gr;
    u32 green = rgba(50, 150, 70, 255), brown = rgba(110, 75, 45, 255);
    if (p->kind == 0) {
        float h = 22 * gr, tx = p->x + sway, ty = gy - h;
        lineS(p->x, gy + 1, tx, ty, 2.0f, green);
        ellS(p->x + sway * 0.4f + 3, gy - h * 0.4f, 4 * gr + 1, 2 * gr + 0.5f, green);
        if (gr > 0.45f) {
            u32 pc = hsv(p->tint, 0.7f, 1, 255);
            for (int k = 0; k < 5; k++) { float a = k * 1.2566f; circS(tx + cosf(a) * 3.2f * gr, ty + sinf(a) * 3.2f * gr, 2.6f * gr, pc); }
            circS(tx, ty, 2.2f * gr, rgba(255, 220, 70, 255));
        } else circS(tx, ty, 2 * gr + 1, green);
    } else if (p->kind == 1) {
        float h = 38 * gr;
        rectS(p->x - 1.5f * gr - 0.5f, gy - h, 3 * gr + 1, h + 2, brown);
        u32 leaf = hsv(0.27f + p->tint * 0.1f, 0.65f, 0.65f, 255), leaf2 = hsv(0.27f + p->tint * 0.1f, 0.55f, 0.8f, 255);
        circS(p->x + sway * 0.6f, gy - h - 4 * gr, 11 * gr + 1, leaf);
        circS(p->x + sway * 0.6f - 3 * gr, gy - h - 7 * gr, 6 * gr + 0.5f, leaf2);
    } else {
        float h = 9 * gr + 1;
        rectS(p->x - 1.8f * gr - 0.5f, gy - h, 3.6f * gr + 1, h + 1, rgba(235, 225, 200, 255));
        float cw = 6.5f * gr + 1.5f;
        ellS(p->x + sway * 0.2f, gy - h, cw, cw * 0.65f, hsv(p->tint * 0.15f, 0.8f, 0.9f, 255));
        if (gr > 0.5f) { circS(p->x - cw * 0.35f, gy - h - 1, 1.2f, rgba(255, 255, 255, 255)); circS(p->x + cw * 0.3f, gy - h - 0.5f, 1.0f, rgba(255, 255, 255, 255)); }
    }
}

static void drawTop(void) {
    float t = gTime, n = gNight;
    u32 topc, botc; skyColors(&topc, &botc);

    // sky
    layer(-1.0f);
    C2D_DrawRectangle(-80 + OX, -40 + OY, 0, 560, 330, topc, topc, botc, botc);
    if (n > 0.35f) for (int i = 0; i < 40; i++) {
        float tw = 0.5f + 0.5f * sinf(t * (1 + hash1(i * 3) * 2) + i);
        circS(hash1(i) * 440 - 20, hash1(i + 100) * 150, 0.8f + hash1(i + 200), rgba(255, 255, 240, (int)(n * 230 * tw)));
    }
    if (n > 0.5f) { circS(330, 48, 14, rgba(250, 250, 225, (int)(n * 255))); circS(325, 44, 12, rgba(14, 18, 60, (int)(n * 120))); }
    else circS(70, 44 + n * 60, 15, rgba(255, 245, 170, 255));
    layer(-0.8f);
    u32 cloud = rgba((int)lerpf(255, 90, n), (int)lerpf(255, 95, n), (int)lerpf(255, 140, n), 215);
    for (int i = 0; i < 3; i++) {
        float cx = fmodf(hash1(i + 50) * 520 + t * (3 + i * 1.5f), 560) - 80, cy = 30 + i * 28;
        ellS(cx, cy, 26, 9, cloud); ellS(cx + 14, cy - 6, 16, 8, cloud); ellS(cx - 15, cy - 3, 14, 7, cloud);
    }

    // far hills
    layer(-0.5f);
    u32 hill1 = rgba((int)lerpf(95, 40, n), (int)lerpf(150, 70, n), (int)lerpf(140, 90, n), 255);
    for (float x = -60; x < 460; x += 8) {
        float h0 = hillY(x), h1 = hillY(x + 8);
        triS(x, h0, x + 8, h1, x, 320, hill1); triS(x + 8, h1, x + 8, 320, x, 320, hill1);
    }

    // world layer: terrain, plants, critters
    layer(0.25f);
    u32 soil = rgba(120, 85, 55, 255), deep = rgba(88, 60, 42, 255), grass = rgba(75, 190, 90, 255);
    rectS(-80, ground[0], 80, 320 - ground[0], soil); rectS(SCR_W, ground[NCELL], 80, 320 - ground[NCELL], soil);
    lineS(-80, ground[0], 0, ground[0], 4, grass); lineS(SCR_W, ground[NCELL], SCR_W + 80, ground[NCELL], 4, grass);
    for (int i = 0; i < NCELL; i++) {
        float x0 = i * CELLW, x1 = x0 + CELLW, y0 = ground[i], y1 = ground[i + 1];
        triS(x0, y0, x1, y1, x0, 320, soil); triS(x1, y1, x1, 320, x0, 320, soil);
        triS(x0, y0 + 26, x1, y1 + 26, x0, 320, deep); triS(x1, y1 + 26, x1, 320, x0, 320, deep);
        lineS(x0, y0, x1, y1, 4, grass);
    }
    for (int i = 0; i < MAXP; i++) if (plant[i].alive) drawPlant(&plant[i]);
    for (int i = 0; i < MAXC; i++) if (crit[i].alive) drawCritter(&crit[i]);
    for (int i = 0; i < MAXPART; i++) {
        const Particle* q = &part[i];
        if (!q->alive) continue;
        float a = clampf(q->life * 2, 0, 1);
        if (q->type == 0) { u32 c = rgba(255, 90, 130, (int)(a * 255)); circS(q->x - 2, q->y, 2.2f, c); circS(q->x + 2, q->y, 2.2f, c); triS(q->x - 4, q->y + 0.5f, q->x + 4, q->y + 0.5f, q->x, q->y + 5, c); }
        else if (q->type == 1) ellS(q->x, q->y, 3.5f, 1.8f, rgba(110, 200, 80, (int)(a * 255)));
        else circS(q->x, q->y, 1.8f, rgba(255, 235, 120, (int)(a * 255)));
    }

    // foreground grass
    layer(0.8f);
    for (float x = -30; x < 440; x += 11) {
        float h = 10 + hash1((int)x) * 14, sw = sinf(t * 1.7f + x * 0.1f) * (1 + gWind * 6);
        u32 gc = rgba(30, 110 + (int)(hash1((int)x + 7) * 40), 55, 255);
        triS(x, 246, x + 6, 246, x + 3 + sw, 246 - h, gc);
    }

    // night tint
    OX = OY = 0;
    if (n > 0.01f) C2D_DrawRectSolid(0, 0, 0, SCR_W, SCR_H, rgba(8, 12, 50, (int)(n * 95)));
    if (n > 0.3f) {
        layer(0.5f);
        for (int k = 0; k < 10; k++) {
            float fx = 200 + 170 * sinf(t * 0.13f * (k + 1) + k), fy = 140 + 60 * sinf(t * 0.21f * (k + 2) + k * 2);
            float gl = n * (0.5f + 0.5f * sinf(t * 3 + k));
            circS(fx, fy, 6, rgba(200, 255, 100, (int)(gl * 60))); circS(fx, fy, 1.8f, rgba(240, 255, 160, (int)(gl * 255)));
        }
    }

    // glass glare + wooden window frame (fixed to the screen)
    layer(-0.3f);
    triS(30, 0, 90, 0, 0, 90, rgba(255, 255, 255, 22)); triS(110, 0, 140, 0, 0, 170, rgba(255, 255, 255, 14));
    OX = OY = 0;
    u32 wood = rgba(70, 48, 36, 255), wood2 = rgba(105, 76, 55, 255);
    rectS(0, 0, SCR_W, 12, wood); rectS(0, SCR_H - 12, SCR_W, 12, wood); rectS(0, 0, 12, SCR_H, wood); rectS(SCR_W - 12, 0, 12, SCR_H, wood);
    rectS(0, 0, SCR_W, 3, wood2); rectS(0, 0, 3, SCR_H, wood2);
    rectS(12, 12, SCR_W - 24, 1.5f, rgba(0, 0, 0, 70)); rectS(12, 12, 1.5f, SCR_H - 24, rgba(0, 0, 0, 70));
}

static void drawBottom(const Input* in, int touchPx, int touchPy) {
    C2D_DrawRectSolid(0, 0, 0, 320, 240, rgba(18, 22, 38, 255));
    u32 topc, botc; skyColors(&topc, &botc);
    C2D_DrawRectangle(0, 0, 0, 320, 192, topc, topc, botc, botc);
    const float S = 0.8f;
    for (int i = 0; i < NCELL; i++) {
        float x0 = i * CELLW * S, x1 = x0 + CELLW * S, y0 = ground[i] * S, y1 = ground[i + 1] * S;
        C2D_DrawTriangle(x0, y0, rgba(120, 85, 55, 255), x1, y1, rgba(120, 85, 55, 255), x0, 192, rgba(100, 70, 45, 255), 0);
        C2D_DrawTriangle(x1, y1, rgba(120, 85, 55, 255), x1, 192, rgba(100, 70, 45, 255), x0, 192, rgba(100, 70, 45, 255), 0);
        C2D_DrawLine(x0, y0, rgba(75, 190, 90, 255), x1, y1, rgba(75, 190, 90, 255), 2.5f, 0);
    }
    for (int i = 0; i < MAXP; i++) if (plant[i].alive) {
        const Plant* p = &plant[i];
        u32 pc = p->kind == 0 ? hsv(p->tint, 0.7f, 1, 255) : (p->kind == 1 ? rgba(40, 140, 60, 255) : rgba(220, 70, 60, 255));
        float ph = (p->kind == 1 ? 26 : (p->kind == 0 ? 16 : 6)) * p->growth + 2;
        C2D_DrawCircleSolid(p->x * S, groundAt(p->x) * S - ph * S, 2.0f + p->growth * (p->kind == 1 ? 4.0f : 1.0f), 0, pc);
    }
    for (int i = 0; i < MAXC; i++) if (crit[i].alive) {
        const Critter* c = &crit[i];
        C2D_DrawEllipseSolid(c->x * S - 6, groundAt(c->x) * S - 12, 0, 12, 9, hsv(c->g.hue, 0.65f, 0.95f, 255));
    }
    if (in->touching && touchPy < 192) C2D_DrawCircleSolid(touchPx, touchPy, 0, 9, rgba(255, 255, 255, 70));

    txt("L/R tool   Y recenter   SELECT time of day   START quit", 4, 1, 0.38f, rgba(255, 255, 255, 190));
    const char* tn[4] = { "Time: real clock", "Time: noon", "Time: dusk", "Time: night" };
    if (gTimeMode) txt(tn[gTimeMode], 4, 12, 0.4f, rgba(255, 235, 140, 230));
    if (gWind > 0.2f) txt("Wind!", 270, 1, 0.45f, rgba(190, 240, 255, 255));

    if (gMsgT > 0) {
        C2D_DrawRectSolid(8, 70, 0, 304, 44, rgba(10, 12, 25, 215));
        txt(gMsg, 14, 84, 0.46f, rgba(255, 255, 255, 255));
    }

    for (int i = 0; i < TOOL_COUNT; i++) {
        float bx = 4 + i * 78;
        bool sel = (i == gTool);
        C2D_DrawRectSolid(bx, 198, 0, 74, 38, sel ? rgba(80, 170, 110, 255) : rgba(48, 56, 84, 255));
        C2D_DrawRectSolid(bx, 198, 0, 74, 3, sel ? rgba(150, 240, 170, 255) : rgba(75, 85, 120, 255));
        const char* label = (i == TOOL_PLANT) ? plantNames[gPlantKind] : toolNames[i];
        txt(label, bx + 8, 209, 0.55f, rgba(255, 255, 255, 255));
    }
}

// ---------------------------------------------------------------- main
int main(int argc, char** argv) {
    (void)argc; (void)argv;
    gfxInitDefault();
    C3D_Init(C3D_DEFAULT_CMDBUF_SIZE);
    C2D_Init(8192);
    C2D_Prepare();
    gfxSet3D(true);
    C3D_RenderTarget* topL = C2D_CreateScreenTarget(GFX_TOP, GFX_LEFT);
    C3D_RenderTarget* topR = C2D_CreateScreenTarget(GFX_TOP, GFX_RIGHT);
    C3D_RenderTarget* bot  = C2D_CreateScreenTarget(GFX_BOTTOM, GFX_LEFT);
    dynBuf = C2D_TextBufNew(2048);

    srand((unsigned)time(NULL));
    HIDUSER_EnableAccelerometer();
    micStart();
    if (!loadWorld()) newWorld();

    accelVector lastAcc = { 0, 0, 0 };
    float prevTX = 0, shakeCd = 0;
    const float dt = 1.0f / 60.0f;

    while (aptMainLoop()) {
        hidScanInput();
        u32 kDown = hidKeysDown(), kHeld = hidKeysHeld();
        if (kDown & KEY_START) break;

        // sensors
        accelVector acc; hidAccelRead(&acc);
        float mag = sqrtf((float)(acc.x * acc.x + acc.y * acc.y + acc.z * acc.z)); if (mag < 1) mag = 1;
        float nx = acc.x / mag, ny = acc.y / mag;
        if (!gNeutralSet || (kDown & KEY_Y)) { gNeutralY = ny; gNeutralSet = true; }
        float tgx = clampf(nx * 3.0f, -1, 1), tgy = clampf((ny - gNeutralY) * 3.0f, -1, 1);
        gTiltX += (tgx - gTiltX) * 0.2f; gTiltY += (tgy - gTiltY) * 0.2f;
        int dsh = abs(acc.x - lastAcc.x) + abs(acc.y - lastAcc.y) + abs(acc.z - lastAcc.z);
        lastAcc = acc;
        shakeCd -= dt;
        Input in = { false, 0, false };
        if (dsh > 350 && shakeCd <= 0) { in.shake = true; shakeCd = 2.0f; }
        gSlider = osGet3DSliderState();

        // touch + tools
        touchPosition tp = { 0, 0 };
        if (kHeld & KEY_TOUCH) hidTouchRead(&tp);
        bool touching = (kHeld & KEY_TOUCH) != 0;
        in.touching = touching && tp.py < 192;
        in.touchX = tp.px * 1.25f;
        if (kDown & KEY_R) gTool = (gTool + 1) % TOOL_COUNT;
        if (kDown & KEY_L) gTool = (gTool + TOOL_COUNT - 1) % TOOL_COUNT;
        if (kDown & KEY_SELECT) gTimeMode = (gTimeMode + 1) % 4;
        if (kDown & KEY_TOUCH) {
            if (tp.py >= 196) {
                int b = tp.px / 78; if (b >= TOOL_COUNT) b = TOOL_COUNT - 1;
                if (b == gTool && b == TOOL_PLANT) gPlantKind = (gPlantKind + 1) % 3;
                gTool = b;
            } else if (tp.py < 192) {
                if (gTool == TOOL_PLANT && countPlants() < MAXP) { spawnPlant(in.touchX, gPlantKind, 0.15f); for (int k = 0; k < 4; k++) spawnPart(2, in.touchX, groundAt(in.touchX) - 6, (frand() - 0.5f) * 30, -15 - frand() * 20, 0.6f); }
                if (gTool == TOOL_CRITTER && spawnCritter(in.touchX, randGenome(), 0.8f) >= 0) { for (int k = 0; k < 6; k++) spawnPart(2, in.touchX, groundAt(in.touchX) - 10, (frand() - 0.5f) * 50, -15 - frand() * 30, 0.7f); }
            }
        }
        if (in.touching) {
            if (gTool == TOOL_RAISE) editTerrain(in.touchX, 1, dt);
            if (gTool == TOOL_DIG) editTerrain(in.touchX, -1, dt);
        }

        // idle tracking (activity wakes the critters)
        if ((kHeld | kDown) || touching || in.shake || fabsf(tgx - prevTX) > 0.03f) gIdle = 0; else gIdle += dt;
        prevTX = tgx;

        gNight = nightFromHour(hourOfDay());
        updateWorld(&in, dt);
        if (gMsgT > 0) gMsgT -= dt;
        gSaveT += dt; if (gSaveT > 30) { gSaveT = 0; saveWorld(); }

        // render
        bool stereo = gSlider > 0.01f;
        gfxSet3D(stereo);
        C3D_FrameBegin(C3D_FRAME_SYNCDRAW);
        C2D_TextBufClear(dynBuf);
        C2D_TargetClear(topL, rgba(0, 0, 0, 255)); C2D_SceneBegin(topL);
        gEye = -1; drawTop();
        if (stereo) { C2D_TargetClear(topR, rgba(0, 0, 0, 255)); C2D_SceneBegin(topR); gEye = 1; drawTop(); }
        OX = OY = 0;
        C2D_TargetClear(bot, rgba(0, 0, 0, 255)); C2D_SceneBegin(bot);
        drawBottom(&in, tp.px, tp.py);
        C3D_FrameEnd(0);
    }

    saveWorld();
    micStop();
    HIDUSER_DisableAccelerometer();
    C2D_TextBufDelete(dynBuf);
    C2D_Fini(); C3D_Fini(); gfxExit();
    return 0;
}
