#include <nds.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_ENEMIES 28
#define MAX_GEMS    28
#define MAX_RAIN    22
#define SCREEN_W    256
#define SCREEN_H    192
#define WORLD_W     512
#define WORLD_H     384

// 16-bit DS color with required alpha bit (BIT(15))
#define COL(r, g, b) (RGB15((r), (g), (b)) | BIT(15))

typedef enum {
    STATE_MENU,
    STATE_PLAY,
    STATE_PAUSE,
    STATE_LEVELUP,
    STATE_GAMEOVER
} GameState;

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

// Offscreen buffers to completely eliminate screen flickering
static u16 topBuf[SCREEN_W * SCREEN_H];
static u16 subBuf[SCREEN_W * SCREEN_H];
static u16 worldBg[WORLD_W * WORLD_H];

// Fast filled rectangle on any buffer of given width/height
static inline void drawRectEx(u16* buf, int bw, int bh, int x, int y, int w, int h, u16 color) {
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > bw) w = bw - x;
    if (y + h > bh) h = bh - y;
    if (w <= 0 || h <= 0) return;

    color |= BIT(15);
    for (int j = y; j < y + h; j++) {
        u16* row = &buf[j * bw + x];
        for (int i = 0; i < w; i++) row[i] = color;
    }
}

static inline void drawRect(u16* fb, int x, int y, int w, int h, u16 color) {
    drawRectEx(fb, SCREEN_W, SCREEN_H, x, y, w, h, color);
}

static void drawPanel(u16* fb, int x, int y, int w, int h, u16 fill, u16 border, u16 highlight) {
    drawRect(fb, x, y, w, h, border);
    drawRect(fb, x + 2, y + 2, w - 4, h - 4, fill);
    drawRect(fb, x + 2, y + 2, w - 4, 2, highlight);
}

// Compact 3x5 bitmap font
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
    static const u8 C[5]={0b111,0b100,0b100,0b100,0b111};
    static const u8 D[5]={0b110,0b101,0b101,0b101,0b110};
    static const u8 E[5]={0b111,0b100,0b110,0b100,0b111};
    static const u8 F[5]={0b111,0b100,0b110,0b100,0b100};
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
    static const u8 U[5]={0b101,0b101,0b101,0b101,0b111};
    static const u8 V[5]={0b101,0b101,0b101,0b101,0b010};
    static const u8 W[5]={0b101,0b101,0b101,0b111,0b101};
    static const u8 X[5]={0b101,0b101,0b010,0b101,0b101};
    static const u8 Y[5]={0b101,0b101,0b010,0b010,0b010};
    static const u8 PLS[5]={0b000,0b010,0b111,0b010,0b000};
    static const u8 SLH[5]={0b001,0b001,0b010,0b100,0b100};
    if (c >= '0' && c <= '9') return FONT_DIGITS[c - '0'];
    switch (c) {
        case 'A': return A; case 'B': return B; case 'C': return C; case 'D': return D;
        case 'E': return E; case 'F': return F; case 'G': return G; case 'H': return H;
        case 'I': return I; case 'K': return K; case 'L': return L; case 'M': return M;
        case 'N': return N; case 'O': return O; case 'P': return P; case 'R': return R;
        case 'S': return S; case 'T': return T; case 'U': return U; case 'V': return V;
        case 'W': return W; case 'X': return X; case 'Y': return Y;
        case '+': return PLS; case '/': return SLH;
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

// Orbit lookup table (32 steps = full circle)
static const s8 ORBIT_DX[32] = {
    30, 29, 27, 25, 21, 16, 11, 6, 0, -6,-11,-16,-21,-25,-27,-29,
   -30,-29,-27,-25,-21,-16,-11,-6, 0,  6, 11, 16, 21, 25, 27, 29
};
static const s8 ORBIT_DY[32] = {
     0,  5, 10, 15, 20, 23, 25, 27, 28, 27, 25, 23, 20, 15, 10,  5,
     0, -5,-10,-15,-20,-23,-25,-27,-28,-27,-25,-23,-20,-15,-10, -5
};

// Detailed zoomed-in animated hero (drawn in screen coordinates relative to camera)
static void drawPlayer(u16* fb, int x, int y, int facing, int moving, int frame, int bonkTimer, int bonkRange) {
    int bob = moving ? ((frame >> 2) & 1) : ((frame >> 4) & 1);
    int step = moving ? (((frame >> 2) & 1) ? 2 : -2) : 0;

    // Expanding bonk shockwave ring
    if (bonkTimer > 0) {
        int r = 16 + (10 - bonkTimer) * (bonkRange / 10);
        u16 ringCol = (bonkTimer > 5) ? COL(31, 30, 12) : COL(14, 31, 14);
        drawRect(fb, x - r, y - r, r * 2, 2, ringCol);
        drawRect(fb, x - r, y + r - 2, r * 2, 2, ringCol);
        drawRect(fb, x - r, y - r, 2, r * 2, ringCol);
        drawRect(fb, x + r - 2, y - r, 2, r * 2, ringCol);
    }

    // Soft oval shadow
    drawRect(fb, x - 7, y + 8, 14, 4, COL(4, 7, 3));
    drawRect(fb, x - 5, y + 9, 10, 2, COL(3, 5, 2));

    // Boots & animated legs
    drawRect(fb, x - 5, y + 4 + (step > 0 ? -2 : 0), 4, 5, COL(28, 22, 18));
    drawRect(fb, x - 5, y + 7 + (step > 0 ? -2 : 0), 4, 2, COL(10, 6, 4));
    drawRect(fb, x + 1, y + 4 + (step < 0 ? -2 : 0), 4, 5, COL(28, 22, 18));
    drawRect(fb, x + 1, y + 7 + (step < 0 ? -2 : 0), 4, 2, COL(10, 6, 4));

    // Tunic / outfit with highlight
    drawRect(fb, x - 7, y - 2 - bob, 14, 7, COL(3, 12, 6));
    drawRect(fb, x - 5, y - 1 - bob, 10, 5, COL(6, 18, 9));
    drawRect(fb, x - 5, y - 6 - bob, 10, 5, COL(28, 28, 24)); // light shirt
    drawRect(fb, x - 5, y - 6 - bob, 10, 1, COL(31, 31, 28)); // top shine

    // Swinging arms
    drawRect(fb, x - 8, y - 4 - bob + (step >> 1), 3, 5, COL(28, 22, 18));
    drawRect(fb, x + 5, y - 4 - bob - (step >> 1), 3, 5, COL(28, 22, 18));

    // Head, dark hair, ponytail & red ribbon
    drawRect(fb, x - 6, y - 15 - bob, 12, 9, COL(3, 3, 4));
    drawRect(fb, x - 3, y - 19 - bob, 6, 4, COL(3, 3, 4));
    drawRect(fb, x - 2, y - 17 - bob, 4, 2, COL(26, 5, 5));   // red ribbon
    drawRect(fb, x - 4, y - 12 - bob, 8, 6, COL(29, 23, 19)); // face
    int eyeOff = facing;
    drawRect(fb, x - 3 + eyeOff, y - 10 - bob, 2, 3, COL(2, 2, 3));
    drawRect(fb, x + 1 + eyeOff, y - 10 - bob, 2, 3, COL(2, 2, 3));
}

// Glowing orbiting fireball wisp + fiery trail
static void drawOrbitFlame(u16* fb, int px, int py, int idx) {
    int i2 = (idx - 2) & 31;
    int i3 = (idx - 4) & 31;
    int i4 = (idx - 6) & 31;

    drawRect(fb, px + ORBIT_DX[i4] - 1, py + ORBIT_DY[i4] - 1, 3, 3, COL(20, 3, 1));
    drawRect(fb, px + ORBIT_DX[i3] - 2, py + ORBIT_DY[i3] - 2, 4, 4, COL(28, 6, 2));
    drawRect(fb, px + ORBIT_DX[i2] - 3, py + ORBIT_DY[i2] - 3, 6, 6, COL(31, 14, 2));

    int fx = px + ORBIT_DX[idx];
    int fy = py + ORBIT_DY[idx];
    drawRect(fb, fx - 5, fy - 5, 10, 10, COL(31, 6, 2));
    drawRect(fb, fx - 4, fy - 4, 8, 8, COL(31, 22, 4));
    drawRect(fb, fx - 2, fy - 2, 4, 4, COL(31, 31, 24));
}

static void drawEnemy(u16* fb, int x, int y, int flash, int frame, int animOff) {
    int hop = ((frame + animOff) >> 3) & 1;
    drawRect(fb, x - 6, y + 6, 12, 3, COL(4, 6, 3));

    u16 body = flash ? COL(31, 31, 31) : COL(14, 5, 19);
    u16 top  = flash ? COL(31, 31, 31) : COL(20, 9, 25);
    u16 leg  = flash ? COL(31, 18, 18) : COL(24, 6, 8);
    u16 eye  = COL(14, 29, 31);

    drawRect(fb, x - 7, y - 5 - hop, 14, 9, body);
    drawRect(fb, x - 5, y - 7 - hop, 10, 3, top);
    drawRect(fb, x - 8, y - 1, 3, 5, leg);
    drawRect(fb, x + 5, y - 1, 3, 5, leg);
    drawRect(fb, x - 3, y - 3 - hop, 2, 3, eye);
    drawRect(fb, x + 1, y - 3 - hop, 2, 3, eye);
}

static void drawGem(u16* fb, int x, int y, int frame) {
    int pulse = (frame & 8) ? 1 : 0;
    drawRect(fb, x - 4 - pulse, y - 4 - pulse, 8 + pulse * 2, 8 + pulse * 2, COL(6, 22, 8));
    drawRect(fb, x - 3, y - 3, 6, 6, COL(12, 31, 14));
    drawRect(fb, x - 1, y - 1, 2, 2, COL(28, 31, 28));
}

// Build larger 512x384 sunlit forest-and-water world map
static void buildWorldBackground(void) {
    for (int y = 0; y < WORLD_H; y++) {
        for (int x = 0; x < WORLD_W; x++) {
            int hash = (x * 37 + y * 17) ^ (x * y);
            int waveL = 36 + ((y >> 4) & 3) * 4;
            int waveR = WORLD_W - 40 - (((y + 16) >> 4) & 3) * 4;
            if (x < waveL || x > waveR || y < 28 || y > WORLD_H - 28) {
                if (x == waveL - 1 || x == waveR + 1 || y == 27 || y == WORLD_H - 28)
                    worldBg[y * WORLD_W + x] = COL(20, 29, 31); // water foam
                else if ((hash & 31) == 0)
                    worldBg[y * WORLD_W + x] = COL(9, 24, 28);
                else
                    worldBg[y * WORLD_W + x] = COL(5, 16, 21);
            } else {
                int sunlit = ((x + y) < 420);
                if (sunlit) {
                    if ((hash & 31) < 6) worldBg[y * WORLD_W + x] = COL(16, 21, 6);
                    else if ((hash & 15) == 0) worldBg[y * WORLD_W + x] = COL(19, 23, 8);
                    else worldBg[y * WORLD_W + x] = COL(13, 18, 5);
                } else {
                    if ((hash & 31) < 6) worldBg[y * WORLD_W + x] = COL(9, 13, 3);
                    else if ((hash & 15) == 0) worldBg[y * WORLD_W + x] = COL(11, 16, 4);
                    else worldBg[y * WORLD_W + x] = COL(8, 12, 3);
                }
            }
        }
    }

    // Two wooden bridges crossing the rivers
    for (int y = 172; y < 208; y++) {
        for (int x = 0; x < 48; x++) {
            u16 c = ((x & 3) == 0) ? COL(8, 5, 2) : ((y == 172 || y == 207) ? COL(10, 6, 2) : COL(17, 11, 4));
            worldBg[y * WORLD_W + x] = c;
        }
        for (int x = WORLD_W - 48; x < WORLD_W; x++) {
            u16 c = ((x & 3) == 0) ? COL(8, 5, 2) : ((y == 172 || y == 207) ? COL(10, 6, 2) : COL(17, 11, 4));
            worldBg[y * WORLD_W + x] = c;
        }
    }

    // Mushrooms, flowers, and stones across the big map
    for (int i = 0; i < 24; i++) {
        int mx = 56 + ((i * 83) % (WORLD_W - 112));
        int my = 48 + ((i * 67) % (WORLD_H - 96));
        if (i % 3 == 0) {
            u16 cap = (i & 1) ? COL(26, 5, 5) : COL(16, 10, 5);
            drawRectEx(worldBg, WORLD_W, WORLD_H, mx, my, 6, 3, cap);
            drawRectEx(worldBg, WORLD_W, WORLD_H, mx + 1, my + 3, 4, 3, COL(26, 24, 20));
        } else if (i % 3 == 1) {
            drawRectEx(worldBg, WORLD_W, WORLD_H, mx, my, 3, 3, (i & 2) ? COL(31, 28, 12) : COL(28, 18, 28));
            drawRectEx(worldBg, WORLD_W, WORLD_H, mx + 1, my + 1, 1, 1, COL(31, 31, 31));
        } else {
            drawRectEx(worldBg, WORLD_W, WORLD_H, mx, my, 10, 6, COL(12, 13, 12));
            drawRectEx(worldBg, WORLD_W, WORLD_H, mx + 1, my + 1, 8, 2, COL(18, 20, 16));
        }
    }
}

static void spawnEnemy(Enemy* e) {
    int side = rand() % 4;
    if (side == 0) { e->x = (48 + (rand() % (WORLD_W - 96))) << 4; e->y = 36 << 4; }
    else if (side == 1) { e->x = (48 + (rand() % (WORLD_W - 96))) << 4; e->y = (WORLD_H - 36) << 4; }
    else if (side == 2) { e->x = 48 << 4; e->y = (36 + (rand() % (WORLD_H - 72))) << 4; }
    else { e->x = (WORLD_W - 48) << 4; e->y = (36 + (rand() % (WORLD_H - 72))) << 4; }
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

// Render the bottom screen to offscreen subBuf (no flicker!)
static void drawSubScreen(GameState state, int hp, int maxHp, int xp, int xpNeed, int level, int stage, int kills,
                          int orbitLevel, int selectedCard, int frame) {
    drawRect(subBuf, 0, 0, SCREEN_W, SCREEN_H, COL(4, 7, 5));

    if (state == STATE_MENU) {
        drawPanel(subBuf, 18, 20, 220, 44, COL(7, 12, 7), COL(18, 22, 10), COL(24, 28, 12));
        drawText(subBuf, 44, 34, "MEGABONK DS", COL(31, 28, 12), 2);

        int pulse = (frame & 16) ? COL(16, 28, 10) : COL(12, 24, 8);
        drawPanel(subBuf, 64, 92, 128, 42, COL(8, 18, 7), pulse, COL(24, 31, 14));
        drawText(subBuf, 98, 106, "PLAY", COL(31, 31, 24), 2);

        drawText(subBuf, 36, 156, "TAP PLAY OR PRESS A", COL(20, 24, 18), 1);
        return;
    }

    if (state == STATE_PAUSE) {
        drawPanel(subBuf, 42, 46, 172, 100, COL(7, 11, 7), COL(24, 26, 12), COL(31, 30, 16));
        drawText(subBuf, 78, 66, "PAUSED", COL(31, 28, 12), 2);
        drawText(subBuf, 48, 104, "PRESS START TO RESUME", COL(24, 28, 22), 1);
        return;
    }

    if (state == STATE_LEVELUP) {
        drawPanel(subBuf, 12, 8, 232, 28, COL(8, 16, 8), COL(28, 30, 12), COL(31, 31, 18));
        drawText(subBuf, 64, 15, "LEVEL UP", COL(31, 30, 12), 2);

        const char* names[3] = {
            (orbitLevel == 0) ? "FIREBALL" : "ORBIT+",
            "BONK+",
            "HEAL+HP"
        };
        const char* descs[3] = {
            (orbitLevel == 0) ? "UNLOCK ORB" : "FASTER ORB",
            "BIGGER BLAST",
            "+3HP +1MAX"
        };
        u16 icons[3] = { COL(31, 12, 2), COL(14, 31, 14), COL(30, 8, 8) };

        for (int i = 0; i < 3; i++) {
            int cx = 12 + i * 79;
            int sel = (i == selectedCard);
            u16 border = sel ? COL(31, 30, 12) : COL(14, 18, 10);
            u16 fill   = sel ? COL(10, 16, 9)  : COL(6, 9, 6);
            drawPanel(subBuf, cx, 46, 74, 114, fill, border, sel ? COL(31, 31, 20) : COL(18, 22, 12));
            drawRect(subBuf, cx + 25, 60, 24, 24, icons[i]);
            drawText(subBuf, cx + 8, 98, names[i], COL(31, 31, 28), 1);
            drawText(subBuf, cx + 6, 120, descs[i], COL(20, 24, 18), 1);
        }
        drawText(subBuf, 34, 170, "TAP CARD OR DPAD + A", COL(22, 26, 18), 1);
        return;
    }

    // Standard polished gameplay HUD
    drawPanel(subBuf, 12, 10, 232, 26, COL(7, 11, 7), COL(18, 22, 10), COL(24, 28, 12));
    drawText(subBuf, 64, 16, "MEGABONK", COL(31, 28, 12), 2);

    // HP Bar
    drawPanel(subBuf, 12, 44, 232, 34, COL(6, 9, 6), COL(14, 18, 10), COL(18, 22, 12));
    drawText(subBuf, 20, 54, "HP", COL(30, 12, 12), 2);
    drawRect(subBuf, 56, 53, 144, 14, COL(3, 3, 3));
    int hpW = (hp * 140) / maxHp;
    if (hpW < 0) hpW = 0;
    drawRect(subBuf, 58, 55, hpW, 10, COL(28, 6, 6));
    drawRect(subBuf, 58, 55, hpW, 3, COL(31, 14, 14));
    char buf[16];
    sprintf(buf, "%d/%d", hp, maxHp);
    drawText(subBuf, 206, 56, buf, COL(30, 30, 28), 1);

    // XP Bar
    drawPanel(subBuf, 12, 84, 232, 34, COL(6, 9, 6), COL(14, 18, 10), COL(18, 22, 12));
    drawText(subBuf, 20, 94, "XP", COL(12, 31, 14), 2);
    drawRect(subBuf, 56, 93, 144, 14, COL(3, 3, 3));
    int xpW = (xp * 140) / xpNeed;
    if (xpW > 140) xpW = 140;
    drawRect(subBuf, 58, 95, xpW, 10, COL(8, 26, 10));
    drawRect(subBuf, 58, 95, xpW, 3, COL(18, 31, 18));
    sprintf(buf, "LV%d", level);
    drawText(subBuf, 206, 96, buf, COL(18, 31, 18), 1);

    // Stage & Kills stat cards
    drawPanel(subBuf, 12, 126, 112, 52, COL(6, 9, 6), COL(14, 18, 10), COL(18, 22, 12));
    drawText(subBuf, 22, 134, "STAGE", COL(22, 24, 18), 1);
    sprintf(buf, "%d", stage);
    drawText(subBuf, 22, 148, buf, COL(31, 28, 12), 3);

    drawPanel(subBuf, 132, 126, 112, 52, COL(6, 9, 6), COL(14, 18, 10), COL(18, 22, 12));
    drawText(subBuf, 142, 134, "KILLS", COL(22, 24, 18), 1);
    sprintf(buf, "%d", kills);
    drawText(subBuf, 142, 148, buf, COL(28, 30, 30), 3);

    // Fireball passive badge (lit only once unlocked!)
    if (orbitLevel > 0) {
        int pGlow = (frame & 16) ? 1 : 0;
        drawRect(subBuf, 98, 146, 14, 14, COL(31, 8, 2));
        drawRect(subBuf, 100 - pGlow, 148 - pGlow, 10 + pGlow * 2, 10 + pGlow * 2, COL(31, 24, 6));
    } else {
        drawRect(subBuf, 98, 146, 14, 14, COL(5, 7, 5));
    }
}

static void resetGame(int* px, int* py, int* hp, int* maxHp, int* xp, int* xpNeed,
                      int* level, int* kills, int* stage, int* orbitLevel, int* bonkRange,
                      int* frame, Enemy enemies[], Gem gems[]) {
    *px = (WORLD_W / 2) << 4;
    *py = (WORLD_H / 2) << 4;
    *hp = 10; *maxHp = 10;
    *xp = 0; *xpNeed = 4;
    *level = 1; *kills = 0; *stage = 1;
    *orbitLevel = 0;
    *bonkRange = 36;
    *frame = 0;
    for (int i = 0; i < MAX_ENEMIES; i++) enemies[i].alive = 0;
    for (int i = 0; i < 4; i++) spawnEnemy(&enemies[i]);
    for (int i = 0; i < MAX_GEMS; i++) gems[i].active = 0;
}

int main(void) {
    // Top screen: 16-bit framebuffer (MODE_5_2D + VRAM_A)
    videoSetMode(MODE_5_2D);
    vramSetBankA(VRAM_A_MAIN_BG);
    int bg = bgInit(3, BgType_Bmp16, BgSize_B16_256x256, 0, 0);
    u16* fb = bgGetGfxPtr(bg);

    // Bottom screen: 16-bit framebuffer (MODE_5_2D + VRAM_C)
    videoSetModeSub(MODE_5_2D);
    vramSetBankC(VRAM_C_SUB_BG);
    int subBg = bgInitSub(3, BgType_Bmp16, BgSize_B16_256x256, 0, 0);
    u16* subFb = bgGetGfxPtr(subBg);

    buildWorldBackground();

    GameState state = STATE_MENU;
    int px, py, hp, maxHp, xp, xpNeed, level, kills, stage, orbitLevel, bonkRange, frame;
    int facing = 1, bonkTimer = 0, hurtTimer = 0, selectedCard = 0, playFrame = 0;
    int subDirty = 1;

    Enemy enemies[MAX_ENEMIES];
    Gem gems[MAX_GEMS];
    RainDrop rain[MAX_RAIN];
    resetGame(&px, &py, &hp, &maxHp, &xp, &xpNeed, &level, &kills, &stage, &orbitLevel, &bonkRange, &playFrame, enemies, gems);
    frame = 0;
    for (int i = 0; i < MAX_RAIN; i++) {
        rain[i].x = rand() % SCREEN_W;
        rain[i].y = rand() % SCREEN_H;
        rain[i].speed = 3 + (rand() % 3);
    }

    // Draw initial menu screen into subBuf before first frame
    drawSubScreen(state, hp, maxHp, xp, xpNeed, level, stage, kills, orbitLevel, selectedCard, frame);

    while (1) {
        swiWaitForVBlank();
        // Flush CPU cache & push top screen cleanly via DMA
        DC_FlushRange(topBuf, sizeof(topBuf));
        dmaCopy(topBuf, fb, sizeof(topBuf));

        // Only copy bottom screen when it actually changed (huge speedup!)
        if (subDirty) {
            DC_FlushRange(subBuf, sizeof(subBuf));
            dmaCopy(subBuf, subFb, sizeof(subBuf));
            subDirty = 0;
        }

        scanKeys();
        u16 held = keysHeld();
        u16 down = keysDown();
        touchPosition touch;
        touchRead(&touch);
        frame++;

        if (state == STATE_MENU) {
            int startTapped = (down & KEY_TOUCH) && touch.px >= 64 && touch.px <= 192 && touch.py >= 92 && touch.py <= 134;
            if ((down & KEY_A) || (down & KEY_START) || startTapped) {
                resetGame(&px, &py, &hp, &maxHp, &xp, &xpNeed, &level, &kills, &stage, &orbitLevel, &bonkRange, &playFrame, enemies, gems);
                state = STATE_PLAY;
                subDirty = 1;
            }
        } else if (state == STATE_PAUSE) {
            if (down & KEY_START) {
                state = STATE_PLAY;
                subDirty = 1;
            }
        } else if (state == STATE_LEVELUP) {
            if (down & KEY_LEFT)  { selectedCard = (selectedCard + 2) % 3; subDirty = 1; }
            if (down & KEY_RIGHT) { selectedCard = (selectedCard + 1) % 3; subDirty = 1; }
            int chosen = -1;
            if (down & KEY_A) chosen = selectedCard;
            if (down & KEY_TOUCH) {
                if (touch.py >= 46 && touch.py <= 160) {
                    if (touch.px >= 12 && touch.px < 86) chosen = 0;
                    else if (touch.px >= 91 && touch.px < 165) chosen = 1;
                    else if (touch.px >= 170 && touch.px < 244) chosen = 2;
                }
            }
            if (chosen != -1) {
                if (chosen == 0) orbitLevel++;
                else if (chosen == 1) bonkRange += 14;
                else if (chosen == 2) { maxHp += 1; hp += 3; if (hp > maxHp) hp = maxHp; }
                state = STATE_PLAY;
                subDirty = 1;
            }
        } else if (state == STATE_PLAY) {
            if (down & KEY_START) {
                state = STATE_PAUSE;
                subDirty = 1;
            } else {
                playFrame++;
                int oldStage = stage;
                stage = 1 + (playFrame / 1200);
                if (stage != oldStage) subDirty = 1;

                int targetActive = 4 + (stage - 1) * 2;
                if (targetActive > MAX_ENEMIES) targetActive = MAX_ENEMIES;

                int activeCount = 0;
                for (int i = 0; i < MAX_ENEMIES; i++) if (enemies[i].alive) activeCount++;
                if (activeCount < targetActive && (playFrame % 45 == 0)) {
                    for (int i = 0; i < MAX_ENEMIES; i++) {
                        if (!enemies[i].alive) { spawnEnemy(&enemies[i]); break; }
                    }
                }

                // Smooth D-pad movement
                int speed = 26;
                if (held & KEY_UP)    py -= speed;
                if (held & KEY_DOWN)  py += speed;
                if (held & KEY_LEFT)  { px -= speed; facing = -1; }
                if (held & KEY_RIGHT) { px += speed; facing = 1; }

                if (px < (42 << 4)) px = (42 << 4);
                if (px > ((WORLD_W - 46) << 4)) px = ((WORLD_W - 46) << 4);
                if (py < (34 << 4)) py = (34 << 4);
                if (py > ((WORLD_H - 34) << 4)) py = ((WORLD_H - 34) << 4);

                int pxi = px >> 4, pyi = py >> 4;
                int orbitIdx = ((playFrame * (orbitLevel > 1 ? 2 : 1)) >> 1) & 31;
                int orbX = pxi + ORBIT_DX[orbitIdx];
                int orbY = pyi + ORBIT_DY[orbitIdx];

                // Manual BONK on A press
                if (down & KEY_A) {
                    bonkTimer = 10;
                    for (int i = 0; i < MAX_ENEMIES; i++) {
                        if (!enemies[i].alive) continue;
                        int ex = enemies[i].x >> 4, ey = enemies[i].y >> 4;
                        if (abs(ex - pxi) <= bonkRange && abs(ey - pyi) <= bonkRange) {
                            enemies[i].alive = 0;
                            kills++;
                            subDirty = 1;
                            spawnGem(gems, ex, ey);
                        }
                    }
                }

                // Enemies & orbiting fireball collision
                int espeed = 4 + (stage / 2);
                if (espeed > 11) espeed = 11;
                for (int i = 0; i < MAX_ENEMIES; i++) {
                    if (!enemies[i].alive) continue;
                    int ex = enemies[i].x, ey = enemies[i].y;
                    if (ex < px) ex += espeed; else if (ex > px) ex -= espeed;
                    if (ey < py) ey += espeed; else if (ey > py) ey -= espeed;
                    enemies[i].x = ex;
                    enemies[i].y = ey;
                    if (enemies[i].flash > 0) enemies[i].flash--;

                    int exi = ex >> 4, eyi = ey >> 4;
                    if (orbitLevel > 0 && abs(exi - orbX) < 12 && abs(eyi - orbY) < 12) {
                        enemies[i].alive = 0;
                        kills++;
                        subDirty = 1;
                        spawnGem(gems, exi, eyi);
                        continue;
                    }

                    if (hurtTimer == 0 && abs(exi - pxi) < 10 && abs(eyi - pyi) < 10) {
                        hp--;
                        hurtTimer = 30;
                        subDirty = 1;
                        if (hp <= 0) {
                            resetGame(&px, &py, &hp, &maxHp, &xp, &xpNeed, &level, &kills, &stage, &orbitLevel, &bonkRange, &playFrame, enemies, gems);
                            state = STATE_MENU;
                        }
                    }
                }

                // Collect XP gems
                for (int i = 0; i < MAX_GEMS; i++) {
                    if (!gems[i].active) continue;
                    int dx = pxi - gems[i].x, dy = pyi - gems[i].y;
                    if (abs(dx) < 34 && abs(dy) < 34) {
                        if (dx > 0) gems[i].x++; else if (dx < 0) gems[i].x--;
                        if (dy > 0) gems[i].y++; else if (dy < 0) gems[i].y--;
                    }
                    if (abs(dx) < 11 && abs(dy) < 11) {
                        gems[i].active = 0;
                        xp++;
                        subDirty = 1;
                        if (xp >= xpNeed) {
                            xp = 0; level++; xpNeed = level * 4;
                            selectedCard = 0;
                            state = STATE_LEVELUP;
                        }
                    }
                }

                if (bonkTimer > 0) bonkTimer--;
                if (hurtTimer > 0) hurtTimer--;
            }
        }

        // Moving camera centered on the player
        int pxi = px >> 4, pyi = py >> 4;
        int camX = pxi - SCREEN_W / 2;
        int camY = pyi - SCREEN_H / 2;
        if (camX < 0) camX = 0;
        if (camY < 0) camY = 0;
        if (camX > WORLD_W - SCREEN_W) camX = WORLD_W - SCREEN_W;
        if (camY > WORLD_H - SCREEN_H) camY = WORLD_H - SCREEN_H;

        // Bonus speedup: fast memcpy per row instead of 192 separate DMA setups
        for (int row = 0; row < SCREEN_H; row++) {
            memcpy(&topBuf[row * SCREEN_W], &worldBg[(camY + row) * WORLD_W + camX], SCREEN_W * sizeof(u16));
        }

        // Draw entities in screen space
        for (int i = 0; i < MAX_GEMS; i++) {
            if (gems[i].active) drawGem(topBuf, gems[i].x - camX, gems[i].y - camY, frame);
        }
        for (int i = 0; i < MAX_ENEMIES; i++) {
            if (enemies[i].alive) drawEnemy(topBuf, (enemies[i].x >> 4) - camX, (enemies[i].y >> 4) - camY, enemies[i].flash, frame, enemies[i].animOffset);
        }
        int movingNow = (state == STATE_PLAY) && (held & (KEY_UP | KEY_DOWN | KEY_LEFT | KEY_RIGHT));
        drawPlayer(topBuf, pxi - camX, pyi - camY, facing, movingNow, frame, bonkTimer, bonkRange);
        if (orbitLevel > 0) {
            int orbitIdx = ((playFrame * (orbitLevel > 1 ? 2 : 1)) >> 1) & 31;
            drawOrbitFlame(topBuf, pxi - camX, pyi - camY, orbitIdx);
        }

        // Gentle diagonal rain
        for (int i = 0; i < MAX_RAIN; i++) {
            if (state == STATE_PLAY || state == STATE_MENU) {
                rain[i].x -= 1;
                rain[i].y += rain[i].speed;
                if (rain[i].y >= SCREEN_H) { rain[i].y = 0; rain[i].x = rand() % SCREEN_W; }
                if (rain[i].x < 0) rain[i].x += SCREEN_W;
            }
            drawRect(topBuf, rain[i].x, rain[i].y, 1, 4, COL(20, 26, 26));
        }

        // Only redraw the bottom screen every 15 frames or when state/UI changes
        if (subDirty || (frame % 15 == 0)) {
            drawSubScreen(state, hp, maxHp, xp, xpNeed, level, stage, kills, orbitLevel, selectedCard, frame);
            subDirty = 1;
        }
    }

    return 0;
}
