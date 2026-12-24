#include <nds.h>
#include <stdio.h>
#include <stdlib.h>

#define MAX_ENEMIES 24
#define MAX_GEMS    24
#define MAX_RAIN    20
#define SCREEN_W    256
#define SCREEN_H    192

// 16-bit DS color with required alpha bit (BIT(15))
#define COL(r, g, b) (RGB15((r), (g), (b)) | BIT(15))

typedef struct {
    int x, y;   // Fixed point (pixel << 4)
    int hp;
    int alive;
    int flash;
    int animOffset;
} Enemy;

typedef struct {
    int x, y;
    int active;
} Gem;

typedef struct {
    int x, y, speed;
} RainDrop;

// Fast filled rectangle on any 16-bit framebuffer
static inline void drawRect(u16* fb, int x, int y, int w, int h, u16 color) {
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > SCREEN_W) w = SCREEN_W - x;
    if (y + h > SCREEN_H) h = SCREEN_H - y;
    if (w <= 0 || h <= 0) return;

    color |= BIT(15);
    for (int j = y; j < y + h; j++) {
        u16* row = &fb[j * SCREEN_W + x];
        for (int i = 0; i < w; i++) row[i] = color;
    }
}

// Simple bordered UI box for the bottom screen
static void drawPanel(u16* fb, int x, int y, int w, int h, u16 fill, u16 border) {
    drawRect(fb, x, y, w, h, border);
    drawRect(fb, x + 2, y + 2, w - 4, h - 4, fill);
}

// Minimal 3x5 pixel font for digits (0-9) and a few uppercase letters on the sub screen
static const u8 FONT_DIGITS[10][5] = {
    {0b111,0b101,0b101,0b101,0b111}, // 0
    {0b010,0b110,0b010,0b010,0b111}, // 1
    {0b111,0b001,0b111,0b100,0b111}, // 2
    {0b111,0b001,0b111,0b001,0b111}, // 3
    {0b101,0b101,0b111,0b001,0b001}, // 4
    {0b111,0b100,0b111,0b001,0b111}, // 5
    {0b111,0b100,0b111,0b101,0b111}, // 6
    {0b111,0b001,0b001,0b010,0b010}, // 7
    {0b111,0b101,0b111,0b101,0b111}, // 8
    {0b111,0b101,0b111,0b001,0b111}  // 9
};

static const u8* getGlyph(char c) {
    static const u8 A[5]={0b111,0b101,0b111,0b101,0b101};
    static const u8 B[5]={0b110,0b101,0b110,0b101,0b110};
    static const u8 E[5]={0b111,0b100,0b110,0b100,0b111};
    static const u8 G[5]={0b111,0b100,0b101,0b101,0b111};
    static const u8 H[5]={0b101,0b101,0b111,0b101,0b101};
    static const u8 I[5]={0b111,0b010,0b010,0b010,0b111};
    static const u8 K[5]={0b101,0b101,0b110,0b101,0b101};
    static const u8 L[5]={0b100,0b100,0b100,0b100,0b111};
    static const u8 M[5]={0b101,0b111,0b101,0b101,0b101};
    static const u8 N[5]={0b111,0b101,0b101,0b101,0b101};
    static const u8 O[5]={0b111,0b101,0b101,0b101,0b111};
    static const u8 P[5]={0b111,0b101,0b111,0b100,0b100};
    static const u8 R[5]={0b110,0b101,0b110,0b101,0b101};
    static const u8 S[5]={0b111,0b100,0b111,0b001,0b111};
    static const u8 T[5]={0b111,0b010,0b010,0b010,0b010};
    static const u8 V[5]={0b101,0b101,0b101,0b101,0b010};
    static const u8 X[5]={0b101,0b101,0b010,0b101,0b101};
    static const u8 CLN[5]={0b000,0b010,0b000,0b010,0b000};
    static const u8 SLH[5]={0b001,0b001,0b010,0b100,0b100};
    if (c >= '0' && c <= '9') return FONT_DIGITS[c - '0'];
    switch (c) {
        case 'A': return A; case 'B': return B; case 'E': return E;
        case 'G': return G; case 'H': return H; case 'I': return I;
        case 'K': return K; case 'L': return L; case 'M': return M;
        case 'N': return N; case 'O': return O; case 'P': return P;
        case 'R': return R; case 'S': return S; case 'T': return T;
        case 'V': return V; case 'X': return X; case ':': return CLN;
        case '/': return SLH;
        default: return NULL;
    }
}

static void drawText(u16* fb, int x, int y, const char* s, u16 color, int scale) {
    while (*s) {
        const u8* g = getGlyph(*s);
        if (g) {
            for (int r = 0; r < 5; r++) {
                for (int c = 0; c < 3; c++) {
                    if (g[r] & (1 << (2 - c))) {
                        drawRect(fb, x + c * scale, y + r * scale, scale, scale, color);
                    }
                }
            }
        }
        x += 4 * scale;
        s++;
    }
}

// Fast integer sin/cos lookup table (32 steps = full circle) for smooth orbiting flame
static const s8 ORBIT_DX[32] = {
    24, 24, 22, 20, 17, 13, 9, 5, 0, -5, -9, -13, -17, -20, -22, -24,
   -24,-24,-22,-20,-17,-13,-9,-5, 0,  5,  9,  13,  17,  20,  22,  24
};
static const s8 ORBIT_DY[32] = {
     0,  4,  8, 12, 16, 18, 20, 22, 22, 22, 20, 18, 16, 12,  8,  4,
     0, -4, -8,-12,-16,-18,-20,-22,-22,-22,-20,-18,-16,-12, -8, -4
};

// Animated forest hero with walk cycle, facing direction, and orbiting red/gold spirit flame
static void drawPlayer(u16* fb, int x, int y, int facing, int moving, int frame, int bonkTimer) {
    int bob = moving ? ((frame >> 2) & 1) : ((frame >> 4) & 1);
    int step = moving ? (((frame >> 2) & 1) ? 2 : -2) : 0;

    // Bonk shockwave ring
    if (bonkTimer > 0) {
        int r = 14 + (10 - bonkTimer) * 2;
        u16 ringCol = (bonkTimer > 5) ? COL(31, 30, 12) : COL(14, 31, 14);
        drawRect(fb, x - r, y - r, r * 2, 2, ringCol);
        drawRect(fb, x - r, y + r - 2, r * 2, 2, ringCol);
        drawRect(fb, x - r, y - r, 2, r * 2, ringCol);
        drawRect(fb, x + r - 2, y - r, 2, r * 2, ringCol);
    }

    // Soft ground shadow
    drawRect(fb, x - 5, y + 6, 10, 3, COL(4, 6, 3));

    // Animated legs
    drawRect(fb, x - 3, y + 3 + (step > 0 ? -1 : 0), 2, 4, COL(28, 22, 18));
    drawRect(fb, x + 1, y + 3 + (step < 0 ? -1 : 0), 2, 4, COL(28, 22, 18));

    // Green tunic / skirt
    drawRect(fb, x - 5, y - 1 - bob, 10, 5, COL(4, 14, 7));
    drawRect(fb, x - 4, y - 4 - bob, 8, 4, COL(26, 26, 22)); // light top

    // Arms swinging slightly when walking
    drawRect(fb, x - 6, y - 2 - bob + (step >> 1), 2, 4, COL(28, 22, 18));
    drawRect(fb, x + 4, y - 2 - bob - (step >> 1), 2, 4, COL(28, 22, 18));

    // Face & hair (matches the crisp top-down hero look)
    drawRect(fb, x - 4, y - 10 - bob, 8, 6, COL(3, 3, 4));    // dark hair
    drawRect(fb, x - 2, y - 13 - bob, 4, 3, COL(3, 3, 4));    // high ponytail/bun
    drawRect(fb, x - 1, y - 12 - bob, 2, 1, COL(24, 5, 5));   // red hair ribbon
    drawRect(fb, x - 3, y - 8 - bob, 6, 4, COL(29, 23, 19));  // face
    int eyeOff = facing; // -1 left, +1 right
    drawRect(fb, x - 2 + eyeOff, y - 7 - bob, 1, 2, COL(2, 2, 3));
    drawRect(fb, x + 1 + eyeOff, y - 7 - bob, 1, 2, COL(2, 2, 3));
}

// Orbiting passive flame + glowing trail
static void drawOrbitFlame(u16* fb, int px, int py, int idx) {
    int i2 = (idx - 2) & 31;
    int i3 = (idx - 4) & 31;

    // Fiery trail
    drawRect(fb, px + ORBIT_DX[i3] - 1, py + ORBIT_DY[i3] - 1, 3, 3, COL(24, 4, 2));
    drawRect(fb, px + ORBIT_DX[i2] - 2, py + ORBIT_DY[i2] - 2, 4, 4, COL(31, 10, 2));

    // Main flame orb
    int fx = px + ORBIT_DX[idx];
    int fy = py + ORBIT_DY[idx];
    drawRect(fb, fx - 4, fy - 4, 8, 8, COL(31, 6, 2));
    drawRect(fb, fx - 3, fy - 3, 6, 6, COL(31, 22, 4));
    drawRect(fb, fx - 1, fy - 1, 3, 3, COL(31, 31, 22));
}

// Animated dark-purple forest bug enemy
static void drawEnemy(u16* fb, int x, int y, int flash, int frame, int animOff) {
    int hop = ((frame + animOff) >> 3) & 1;
    drawRect(fb, x - 5, y + 4, 10, 3, COL(4, 6, 3));

    u16 body = flash ? COL(31, 31, 31) : COL(12, 5, 16);
    u16 leg  = flash ? COL(31, 18, 18) : COL(22, 6, 8);
    u16 eye  = COL(14, 29, 31);

    drawRect(fb, x - 5, y - 4 - hop, 10, 7, body);
    drawRect(fb, x - 4, y - 5 - hop, 8, 2, COL(8, 3, 12));
    drawRect(fb, x - 6, y - 1, 2, 4, leg);
    drawRect(fb, x + 4, y - 1, 2, 4, leg);
    drawRect(fb, x - 2, y - 2 - hop, 2, 2, eye);
    drawRect(fb, x + 1, y - 2 - hop, 2, 2, eye);
}

static void drawGem(u16* fb, int x, int y, int frame) {
    int pulse = (frame & 8) ? 1 : 0;
    drawRect(fb, x - 3 - pulse, y - 3 - pulse, 6 + pulse * 2, 6 + pulse * 2, COL(6, 22, 8));
    drawRect(fb, x - 2, y - 2, 4, 4, COL(12, 31, 14));
    drawRect(fb, x - 1, y - 1, 2, 2, COL(28, 31, 28));
}

// Persistent forest-and-water arena background
static u16 bgBuffer[SCREEN_W * SCREEN_H];

static void buildForestBackground(void) {
    for (int y = 0; y < SCREEN_H; y++) {
        for (int x = 0; x < SCREEN_W; x++) {
            int hash = (x * 37 + y * 17) ^ (x * y);
            // Winding river on left and right edges
            int waveL = 22 + ((y >> 3) & 3) * 2;
            int waveR = SCREEN_W - 26 - (((y + 12) >> 3) & 3) * 2;
            if (x < waveL || x > waveR) {
                if (x == waveL - 1 || x == waveR + 1) bgBuffer[y * SCREEN_W + x] = COL(20, 29, 31); // foam
                else if ((hash & 15) == 0) bgBuffer[y * SCREEN_W + x] = COL(8, 22, 26);
                else bgBuffer[y * SCREEN_W + x] = COL(5, 16, 20);
            } else {
                // Sunlit left moss / darker forest grass right
                int sunlit = (x + (y >> 2) < 130);
                if (sunlit) {
                    if ((hash & 15) < 4) bgBuffer[y * SCREEN_W + x] = COL(15, 20, 6);
                    else if ((hash & 7) == 0) bgBuffer[y * SCREEN_W + x] = COL(18, 22, 8);
                    else bgBuffer[y * SCREEN_W + x] = COL(14, 18, 5);
                } else {
                    if ((hash & 15) < 4) bgBuffer[y * SCREEN_W + x] = COL(9, 13, 3);
                    else if ((hash & 7) == 0) bgBuffer[y * SCREEN_W + x] = COL(11, 16, 4);
                    else bgBuffer[y * SCREEN_W + x] = COL(8, 12, 3);
                }
            }
        }
    }

    // Wooden bridge on the right crossing the water
    for (int y = 96; y < 120; y++) {
        for (int x = 216; x < 256; x++) {
            if ((x & 3) == 0) bgBuffer[y * SCREEN_W + x] = COL(8, 5, 2);
            else if (y == 96 || y == 119) bgBuffer[y * SCREEN_W + x] = COL(10, 6, 2);
            else bgBuffer[y * SCREEN_W + x] = COL(16, 10, 4);
        }
    }

    // Cute tiny red and brown mushrooms scattered on the grass
    int mx[] = {58, 74, 148, 164, 122, 188};
    int my[] = {48, 132, 54, 142, 152, 72};
    for (int i = 0; i < 6; i++) {
        u16 cap = (i & 1) ? COL(24, 5, 5) : COL(16, 10, 5);
        drawRect(bgBuffer, mx[i], my[i], 5, 3, cap);
        drawRect(bgBuffer, mx[i] + 1, my[i] + 3, 3, 2, COL(26, 24, 20));
    }
}

static void spawnEnemy(Enemy* e) {
    int side = rand() % 4;
    if (side == 0) { e->x = (36 + (rand() % (SCREEN_W - 72))) << 4; e->y = 8 << 4; }
    else if (side == 1) { e->x = (36 + (rand() % (SCREEN_W - 72))) << 4; e->y = (SCREEN_H - 8) << 4; }
    else if (side == 2) { e->x = 32 << 4; e->y = (16 + (rand() % (SCREEN_H - 32))) << 4; }
    else { e->x = (SCREEN_W - 36) << 4; e->y = (16 + (rand() % (SCREEN_H - 32))) << 4; }
    e->hp = 1;
    e->alive = 1;
    e->flash = 0;
    e->animOffset = rand() % 16;
}

static void spawnGem(Gem gems[], int x, int y) {
    for (int i = 0; i < MAX_GEMS; i++) {
        if (!gems[i].active) {
            gems[i].x = x;
            gems[i].y = y;
            gems[i].active = 1;
            return;
        }
    }
}

// Draw the polished graphical HUD on the bottom screen
static void drawSubHUD(u16* subFb, int hp, int maxHp, int xp, int xpNeed, int level, int stage, int kills, int frame) {
    // Deep forest-slate backdrop
    drawRect(subFb, 0, 0, SCREEN_W, SCREEN_H, COL(4, 7, 5));

    // Top title banner
    drawPanel(subFb, 12, 10, 232, 28, COL(7, 11, 7), COL(18, 22, 10));
    drawText(subFb, 64, 17, "MEGABONK", COL(31, 28, 12), 2);

    // HP Bar Panel
    drawPanel(subFb, 12, 46, 232, 34, COL(6, 9, 6), COL(14, 18, 10));
    drawText(subFb, 20, 56, "HP", COL(30, 12, 12), 2);
    drawRect(subFb, 56, 55, 144, 14, COL(3, 3, 3));
    int hpW = (hp * 140) / maxHp;
    if (hpW < 0) hpW = 0;
    drawRect(subFb, 58, 57, hpW, 10, COL(28, 6, 6));
    drawRect(subFb, 58, 57, hpW, 3, COL(31, 14, 14));
    char buf[16];
    sprintf(buf, "%d/%d", hp, maxHp);
    drawText(subFb, 206, 58, buf, COL(30, 30, 28), 1);

    // XP Bar Panel
    drawPanel(subFb, 12, 86, 232, 34, COL(6, 9, 6), COL(14, 18, 10));
    drawText(subFb, 20, 96, "XP", COL(12, 31, 14), 2);
    drawRect(subFb, 56, 95, 144, 14, COL(3, 3, 3));
    int xpW = (xp * 140) / xpNeed;
    if (xpW > 140) xpW = 140;
    drawRect(subFb, 58, 97, xpW, 10, COL(8, 26, 10));
    drawRect(subFb, 58, 97, xpW, 3, COL(18, 31, 18));
    sprintf(buf, "LV%d", level);
    drawText(subFb, 206, 98, buf, COL(18, 31, 18), 1);

    // Stage & Kills stat cards
    drawPanel(subFb, 12, 128, 112, 50, COL(6, 9, 6), COL(14, 18, 10));
    drawText(subFb, 22, 136, "STAGE", COL(22, 24, 18), 1);
    sprintf(buf, "%d", stage);
    drawText(subFb, 22, 150, buf, COL(31, 28, 12), 3);

    drawPanel(subFb, 132, 128, 112, 50, COL(6, 9, 6), COL(14, 18, 10));
    drawText(subFb, 142, 136, "KILLS", COL(22, 24, 18), 1);
    sprintf(buf, "%d", kills);
    drawText(subFb, 142, 150, buf, COL(28, 30, 30), 3);

    // Orbit passive icon badge
    int pGlow = (frame & 16) ? 1 : 0;
    drawRect(subFb, 100, 148, 14, 14, COL(31, 8, 2));
    drawRect(subFb, 102 - pGlow, 150 - pGlow, 10 + pGlow * 2, 10 + pGlow * 2, COL(31, 24, 6));
}

int main(void) {
    // Top screen: 16-bit framebuffer (MODE_5_2D + VRAM_A)
    videoSetMode(MODE_5_2D);
    vramSetBankA(VRAM_A_MAIN_BG);
    int bg = bgInit(3, BgType_Bmp16, BgSize_B16_256x256, 0, 0);
    u16* fb = bgGetGfxPtr(bg);

    // Bottom screen: polished 16-bit graphical UI (MODE_5_2D + VRAM_C)
    videoSetModeSub(MODE_5_2D);
    vramSetBankC(VRAM_C_SUB_BG);
    int subBg = bgInitSub(3, BgType_Bmp16, BgSize_B16_256x256, 0, 0);
    u16* subFb = bgGetGfxPtr(subBg);

    buildForestBackground();

    int px = (SCREEN_W / 2) << 4;
    int py = (SCREEN_H / 2) << 4;
    int facing = 1;
    int hp = 10, maxHp = 10;
    int xp = 0, xpNeed = 4, level = 1, kills = 0;
    int stage = 1, bonkTimer = 0, hurtTimer = 0, frame = 0;

    Enemy enemies[MAX_ENEMIES];
    Gem gems[MAX_GEMS];
    RainDrop rain[MAX_RAIN];
    for (int i = 0; i < MAX_ENEMIES; i++) { enemies[i].alive = 0; }
    for (int i = 0; i < 4; i++) spawnEnemy(&enemies[i]); // Calm start: only 4 enemies on Stage 1
    for (int i = 0; i < MAX_GEMS; i++) gems[i].active = 0;
    for (int i = 0; i < MAX_RAIN; i++) {
        rain[i].x = rand() % SCREEN_W;
        rain[i].y = rand() % SCREEN_H;
        rain[i].speed = 3 + (rand() % 3);
    }

    while (1) {
        swiWaitForVBlank();
        scanKeys();
        u16 held = keysHeld();
        u16 down = keysDown();
        frame++;

        // Smooth Stage ramping every 20 seconds (1200 frames)
        stage = 1 + (frame / 1200);
        int targetActive = 4 + (stage - 1) * 2;
        if (targetActive > MAX_ENEMIES) targetActive = MAX_ENEMIES;

        int activeCount = 0;
        for (int i = 0; i < MAX_ENEMIES; i++) {
            if (enemies[i].alive) activeCount++;
        }
        if (activeCount < targetActive && (frame % 45 == 0)) {
            for (int i = 0; i < MAX_ENEMIES; i++) {
                if (!enemies[i].alive) { spawnEnemy(&enemies[i]); break; }
            }
        }

        // Smooth 8-direction D-pad movement
        int speed = 22;
        int moving = 0;
        if (held & KEY_UP)    { py -= speed; moving = 1; }
        if (held & KEY_DOWN)  { py += speed; moving = 1; }
        if (held & KEY_LEFT)  { px -= speed; facing = -1; moving = 1; }
        if (held & KEY_RIGHT) { px += speed; facing = 1; moving = 1; }

        if (px < (32 << 4)) px = (32 << 4);
        if (px > ((SCREEN_W - 36) << 4)) px = ((SCREEN_W - 36) << 4);
        if (py < (16 << 4)) py = (16 << 4);
        if (py > ((SCREEN_H - 16) << 4)) py = ((SCREEN_H - 16) << 4);

        int pxi = px >> 4, pyi = py >> 4;
        int orbitIdx = (frame >> 1) & 31;
        int orbX = pxi + ORBIT_DX[orbitIdx];
        int orbY = pyi + ORBIT_DY[orbitIdx];

        // Manual BONK on A press
        if (down & KEY_A) {
            bonkTimer = 10;
            for (int i = 0; i < MAX_ENEMIES; i++) {
                if (!enemies[i].alive) continue;
                int ex = enemies[i].x >> 4, ey = enemies[i].y >> 4;
                if (abs(ex - pxi) <= 32 && abs(ey - pyi) <= 32) {
                    enemies[i].alive = 0;
                    kills++;
                    spawnGem(gems, ex, ey);
                }
            }
        }

        // Update enemies + orbiting passive collision
        int espeed = 3 + (stage / 2); // starts very slow, gently ramps up
        if (espeed > 10) espeed = 10;
        for (int i = 0; i < MAX_ENEMIES; i++) {
            if (!enemies[i].alive) continue;
            int ex = enemies[i].x, ey = enemies[i].y;
            if (ex < px) ex += espeed;
            else if (ex > px) ex -= espeed;
            if (ey < py) ey += espeed;
            else if (ey > py) ey -= espeed;
            enemies[i].x = ex;
            enemies[i].y = ey;
            if (enemies[i].flash > 0) enemies[i].flash--;

            // Orbiting spirit flame damage
            int exi = ex >> 4, eyi = ey >> 4;
            if (abs(exi - orbX) < 10 && abs(eyi - orbY) < 10) {
                enemies[i].alive = 0;
                kills++;
                spawnGem(gems, exi, eyi);
                continue;
            }

            if (hurtTimer == 0 && abs(exi - pxi) < 8 && abs(eyi - pyi) < 8) {
                hp--;
                hurtTimer = 30;
                if (hp <= 0) {
                    hp = maxHp; xp = 0; level = 1; kills = 0; stage = 1; frame = 0;
                    for (int k = 0; k < MAX_ENEMIES; k++) enemies[k].alive = 0;
                    for (int k = 0; k < 4; k++) spawnEnemy(&enemies[k]);
                    for (int k = 0; k < MAX_GEMS; k++) gems[k].active = 0;
                }
            }
        }

        // Collect XP gems
        for (int i = 0; i < MAX_GEMS; i++) {
            if (!gems[i].active) continue;
            int dx = pxi - gems[i].x, dy = pyi - gems[i].y;
            if (abs(dx) < 28 && abs(dy) < 28) {
                if (dx > 0) gems[i].x++; else if (dx < 0) gems[i].x--;
                if (dy > 0) gems[i].y++; else if (dy < 0) gems[i].y--;
            }
            if (abs(dx) < 9 && abs(dy) < 9) {
                gems[i].active = 0;
                xp++;
                if (xp >= xpNeed) {
                    xp = 0; level++; xpNeed = level * 4;
                    if (hp < maxHp) hp++;
                }
            }
        }

        if (bonkTimer > 0) bonkTimer--;
        if (hurtTimer > 0) hurtTimer--;

        // Copy background to top framebuffer
        dmaCopy(bgBuffer, fb, sizeof(bgBuffer));

        // Draw entities
        for (int i = 0; i < MAX_GEMS; i++) {
            if (gems[i].active) drawGem(fb, gems[i].x, gems[i].y, frame);
        }
        for (int i = 0; i < MAX_ENEMIES; i++) {
            if (enemies[i].alive) drawEnemy(fb, enemies[i].x >> 4, enemies[i].y >> 4, enemies[i].flash, frame, enemies[i].animOffset);
        }
        drawPlayer(fb, pxi, pyi, facing, moving, frame, bonkTimer);
        drawOrbitFlame(fb, pxi, pyi, orbitIdx);

        // Gentle diagonal rain
        for (int i = 0; i < MAX_RAIN; i++) {
            rain[i].x -= 1;
            rain[i].y += rain[i].speed;
            if (rain[i].y >= SCREEN_H) { rain[i].y = 0; rain[i].x = rand() % SCREEN_W; }
            if (rain[i].x < 0) rain[i].x += SCREEN_W;
            drawRect(fb, rain[i].x, rain[i].y, 1, 4, COL(20, 26, 26));
        }

        // Update graphical bottom screen UI every few frames
        if (frame % 6 == 0) {
            drawSubHUD(subFb, hp, maxHp, xp, xpNeed, level, stage, kills, frame);
        }
    }

    return 0;
}
