#include <nds.h>
#include <stdio.h>
#include <stdlib.h>

#define MAX_ENEMIES 24
#define MAX_GEMS    24
#define SCREEN_W    256
#define SCREEN_H    192

typedef struct {
    int x, y;   // Fixed point (pixel << 4)
    int hp;
    int alive;
    int flash;
} Enemy;

typedef struct {
    int x, y;
    int active;
} Gem;

// Helper to draw a solid rectangle directly to the 16-bit framebuffer
static inline void drawRect(u16* fb, int x, int y, int w, int h, u16 color) {
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > SCREEN_W) w = SCREEN_W - x;
    if (y + h > SCREEN_H) h = SCREEN_H - y;
    if (w <= 0 || h <= 0) return;

    for (int j = y; j < y + h; j++) {
        u16* row = &fb[j * SCREEN_W + x];
        for (int i = 0; i < w; i++) {
            row[i] = color;
        }
    }
}

// Draw the player: armored white/blue marine + helmet + gun + floating HP bar
static void drawPlayer(u16* fb, int x, int y, int hp, int maxHp, int bonkTimer) {
    // Bonk shockwave ring
    if (bonkTimer > 0) {
        int r = 14 + (10 - bonkTimer) * 2;
        u16 ringCol = (bonkTimer > 5) ? RGB15(31, 31, 16) : RGB15(10, 31, 12);
        drawRect(fb, x - r, y - r, r * 2, 2, ringCol);
        drawRect(fb, x - r, y + r - 2, r * 2, 2, ringCol);
        drawRect(fb, x - r, y - r, 2, r * 2, ringCol);
        drawRect(fb, x + r - 2, y - r, 2, r * 2, ringCol);
    }

    // Drop shadow
    drawRect(fb, x - 5, y + 6, 10, 3, RGB15(3, 3, 2));

    // Legs / boots
    drawRect(fb, x - 4, y + 3, 3, 4, RGB15(6, 7, 9));
    drawRect(fb, x + 1, y + 3, 3, 4, RGB15(6, 7, 9));

    // Armor torso
    drawRect(fb, x - 5, y - 3, 10, 6, RGB15(26, 27, 29));
    drawRect(fb, x - 4, y - 2, 8, 3, RGB15(12, 16, 24)); // blue chestplate
    drawRect(fb, x - 2, y + 1, 4, 2, RGB15(24, 5, 5));   // red belt/tabard

    // Helmet & glowing visor
    drawRect(fb, x - 4, y - 8, 8, 5, RGB15(28, 28, 30));
    drawRect(fb, x - 2, y - 6, 5, 2, RGB15(6, 28, 31));  // cyan visor

    // Shoulder / weapon
    drawRect(fb, x + 5, y - 2, 4, 2, RGB15(16, 16, 18));

    // Floating HP bar underneath player
    int barW = 14;
    int fillW = (hp * barW) / maxHp;
    if (fillW < 0) fillW = 0;
    drawRect(fb, x - 7, y + 10, barW, 3, RGB15(4, 2, 2));
    drawRect(fb, x - 7, y + 10, fillW, 3, RGB15(28, 6, 6));
}

// Draw alien bug enemy (dark purple carapace + red legs + glowing eye)
static void drawEnemy(u16* fb, int x, int y, int flash) {
    // Shadow
    drawRect(fb, x - 5, y + 4, 10, 3, RGB15(3, 3, 2));

    u16 shell = flash ? RGB15(31, 31, 31) : RGB15(14, 6, 18);
    u16 trim  = flash ? RGB15(31, 20, 20) : RGB15(22, 6, 8);
    u16 eye   = RGB15(14, 28, 31);

    // Body / carapace
    drawRect(fb, x - 5, y - 4, 10, 7, shell);
    drawRect(fb, x - 4, y - 5, 8, 2, RGB15(9, 4, 14));
    // Red claws / legs
    drawRect(fb, x - 6, y - 1, 2, 4, trim);
    drawRect(fb, x + 4, y - 1, 2, 4, trim);
    drawRect(fb, x - 3, y + 3, 2, 2, trim);
    drawRect(fb, x + 1, y + 3, 2, 2, trim);
    // Glowing blue eyes
    drawRect(fb, x - 2, y - 2, 2, 2, eye);
    drawRect(fb, x + 1, y - 2, 2, 2, eye);
}

// Draw glowing green XP orb
static void drawGem(u16* fb, int x, int y, int frame) {
    u16 glow = (frame & 8) ? RGB15(8, 28, 10) : RGB15(4, 20, 6);
    drawRect(fb, x - 3, y - 3, 6, 6, glow);
    drawRect(fb, x - 2, y - 2, 4, 4, RGB15(12, 31, 14));
    drawRect(fb, x - 1, y - 1, 2, 2, RGB15(28, 31, 28));
}

// Draw a persistent textured ground buffer so we copy it fast every frame
static u16 bgBuffer[SCREEN_W * SCREEN_H];

static void buildArenaBackground(void) {
    for (int y = 0; y < SCREEN_H; y++) {
        for (int x = 0; x < SCREEN_W; x++) {
            int hash = (x * 37 + y * 17) ^ (x * y);
            // Dark muddy center vs mossy/rust outer border
            int edge = (x < 28 || x > SCREEN_W - 28 || y < 22 || y > SCREEN_H - 22);
            if (edge) {
                // Mossy olive / rust patches
                if ((hash & 15) < 5) bgBuffer[y * SCREEN_W + x] = RGB15(12, 9, 4);
                else if ((hash & 15) < 10) bgBuffer[y * SCREEN_W + x] = RGB15(9, 8, 4);
                else bgBuffer[y * SCREEN_W + x] = RGB15(14, 7, 4);
            } else {
                // Dark dirt floor
                if ((hash & 31) == 0) bgBuffer[y * SCREEN_W + x] = RGB15(8, 7, 5);
                else if ((hash & 7) == 0) bgBuffer[y * SCREEN_W + x] = RGB15(6, 5, 4);
                else bgBuffer[y * SCREEN_W + x] = RGB15(5, 4, 3);
            }
        }
    }
    // Small stone bunker/gate detail at bottom center
    for (int y = 156; y < 192; y++) {
        for (int x = 92; x < 164; x++) {
            if (x == 92 || x == 163 || y == 156) bgBuffer[y * SCREEN_W + x] = RGB15(20, 19, 17);
            else if (y > 168 && x > 106 && x < 150 && ((x + y) & 7) < 3)
                bgBuffer[y * SCREEN_W + x] = RGB15(22, 13, 3); // hazard stripes
            else
                bgBuffer[y * SCREEN_W + x] = RGB15(11, 11, 10);
        }
    }
}

static void spawnEnemy(Enemy* e) {
    int side = rand() % 4;
    if (side == 0) { e->x = (rand() % SCREEN_W) << 4; e->y = 8 << 4; }
    else if (side == 1) { e->x = (rand() % SCREEN_W) << 4; e->y = (SCREEN_H - 8) << 4; }
    else if (side == 2) { e->x = 8 << 4; e->y = (rand() % SCREEN_H) << 4; }
    else { e->x = (SCREEN_W - 8) << 4; e->y = (rand() % SCREEN_H) << 4; }
    e->hp = 1;
    e->alive = 1;
    e->flash = 0;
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

int main(void) {
    // Top screen: 16-bit framebuffer (MODE_5_2D + BG3 bitmap)
    videoSetMode(MODE_5_2D);
    vramSetBankA(VRAM_A_MAIN_BG);
    int bg = bgInit(3, BgType_Bmp16, BgSize_B16_256x256, 0, 0);
    u16* fb = bgGetGfxPtr(bg);

    // Bottom screen: clean HUD console
    videoSetModeSub(MODE_0_2D);
    consoleDemoInit();

    buildArenaBackground();

    int px = (SCREEN_W / 2) << 4;
    int py = (SCREEN_H / 2) << 4;
    int hp = 10, maxHp = 10;
    int xp = 0, xpNeed = 5, level = 1, kills = 0;
    int bonkTimer = 0, hurtTimer = 0, frame = 0;

    Enemy enemies[MAX_ENEMIES];
    Gem gems[MAX_GEMS];
    for (int i = 0; i < MAX_ENEMIES; i++) spawnEnemy(&enemies[i]);
    for (int i = 0; i < MAX_GEMS; i++) gems[i].active = 0;

    while (1) {
        swiWaitForVBlank();
        scanKeys();
        u16 held = keysHeld();
        u16 down = keysDown();
        frame++;

        // Smooth 8-direction D-pad movement
        int speed = 24; // 1.5 px/frame
        if (held & KEY_UP)    py -= speed;
        if (held & KEY_DOWN)  py += speed;
        if (held & KEY_LEFT)  px -= speed;
        if (held & KEY_RIGHT) px += speed;

        if (px < (10 << 4)) px = (10 << 4);
        if (px > ((SCREEN_W - 10) << 4)) px = ((SCREEN_W - 10) << 4);
        if (py < (12 << 4)) py = (12 << 4);
        if (py > ((SCREEN_H - 14) << 4)) py = ((SCREEN_H - 14) << 4);

        // Press A to BONK nearby enemies (or auto-fire every 45 frames!)
        if ((down & KEY_A) || (frame % 45 == 0)) {
            bonkTimer = 10;
            int pxi = px >> 4, pyi = py >> 4;
            for (int i = 0; i < MAX_ENEMIES; i++) {
                if (!enemies[i].alive) continue;
                int ex = enemies[i].x >> 4;
                int ey = enemies[i].y >> 4;
                int dx = abs(ex - pxi);
                int dy = abs(ey - pyi);
                if (dx <= 34 && dy <= 34) {
                    enemies[i].alive = 0;
                    kills++;
                    spawnGem(gems, ex, ey);
                    spawnEnemy(&enemies[i]);
                }
            }
        }

        // Update enemies chasing player
        int pxi = px >> 4, pyi = py >> 4;
        for (int i = 0; i < MAX_ENEMIES; i++) {
            if (!enemies[i].alive) continue;
            int ex = enemies[i].x, ey = enemies[i].y;
            int espeed = 6 + (level / 2); // steadily faster swarm
            if (ex < px) ex += espeed;
            else if (ex > px) ex -= espeed;
            if (ey < py) ey += espeed;
            else if (ey > py) ey -= espeed;
            enemies[i].x = ex;
            enemies[i].y = ey;
            if (enemies[i].flash > 0) enemies[i].flash--;

            if (hurtTimer == 0 && abs((ex >> 4) - pxi) < 8 && abs((ey >> 4) - pyi) < 8) {
                hp--;
                hurtTimer = 25;
                if (hp <= 0) {
                    hp = maxHp;
                    xp = 0;
                    level = 1;
                    kills = 0;
                    for (int k = 0; k < MAX_ENEMIES; k++) spawnEnemy(&enemies[k]);
                    for (int k = 0; k < MAX_GEMS; k++) gems[k].active = 0;
                }
            }
        }

        // Collect XP gems (with slight magnet pull)
        for (int i = 0; i < MAX_GEMS; i++) {
            if (!gems[i].active) continue;
            int dx = pxi - gems[i].x;
            int dy = pyi - gems[i].y;
            if (abs(dx) < 28 && abs(dy) < 28) {
                if (dx > 0) gems[i].x++; else if (dx < 0) gems[i].x--;
                if (dy > 0) gems[i].y++; else if (dy < 0) gems[i].y--;
            }
            if (abs(dx) < 9 && abs(dy) < 9) {
                gems[i].active = 0;
                xp++;
                if (xp >= xpNeed) {
                    xp = 0;
                    level++;
                    xpNeed = level * 4;
                    if (hp < maxHp) hp++;
                }
            }
        }

        if (bonkTimer > 0) bonkTimer--;
        if (hurtTimer > 0) hurtTimer--;

        // Copy arena background to framebuffer
        dmaCopy(bgBuffer, fb, sizeof(bgBuffer));

        // Draw XP gems
        for (int i = 0; i < MAX_GEMS; i++) {
            if (gems[i].active) drawGem(fb, gems[i].x, gems[i].y, frame);
        }
        // Draw enemies
        for (int i = 0; i < MAX_ENEMIES; i++) {
            if (enemies[i].alive) drawEnemy(fb, enemies[i].x >> 4, enemies[i].y >> 4, enemies[i].flash);
        }
        // Draw player
        drawPlayer(fb, pxi, pyi, hp, maxHp, bonkTimer);

        // Update clean HUD on bottom screen every few frames
        if (frame % 6 == 0) {
            consoleClear();
            printf("\n   === MEGABONK DS ===\n\n");
            printf("   HP:    %d / %d\n", hp, maxHp);
            printf("   LEVEL: %d\n", level);
            printf("   XP:    %d / %d\n", xp, xpNeed);
            printf("   KILLS: %d\n\n", kills);
            printf("   [D-PAD] Move\n");
            printf("   [A]     Manual BONK\n");
            printf("   (Auto-BONK active!)\n");
        }
    }

    return 0;
}
