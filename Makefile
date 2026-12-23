#include <nds.h>
#include <stdio.h>
#include <stdlib.h>

#define MAX_ENEMIES 24
#define MAX_GEMS    24
#define SCREEN_W    256
#define SCREEN_H    192

// Helper macro to set the required alpha bit (BIT(15)) for 16-bit DS bitmap mode
#define COL(r, g, b) (RGB15((r), (g), (b)) | BIT(15))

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

    color |= BIT(15);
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
        u16 ringCol = (bonkTimer > 5) ? COL(31, 31, 16) : COL(10, 31, 12);
        drawRect(fb, x - r, y - r, r * 2, 2, ringCol);
        drawRect(fb, x - r, y + r - 2, r * 2, 2, ringCol);
        drawRect(fb, x - r, y - r, 2, r * 2, ringCol);
        drawRect(fb, x + r - 2, y - r, 2, r * 2, ringCol);
    }

    // Drop shadow
    drawRect(fb, x - 5, y + 6, 10, 3, COL(3, 3, 2));

    // Legs / boots
    drawRect(fb, x - 4, y + 3, 3, 4, COL(6, 7, 9));
    drawRect(fb, x + 1, y + 3, 3, 4, COL(6, 7, 9));

    // Armor torso
    drawRect(fb, x - 5, y - 3, 10, 6, COL(26, 27, 29));
    drawRect(fb, x - 4, y - 2, 8, 3, COL(12, 16, 24)); // blue chestplate
    drawRect(fb, x - 2, y + 1, 4, 2, COL(24, 5, 5));   // red belt/tabard

    // Helmet & glowing visor
    drawRect(fb, x - 4, y - 8, 8, 5, COL(28, 28, 30));
    drawRect(fb, x - 2, y - 6, 5, 2, COL(6, 28, 31));  // cyan visor

    // Shoulder / weapon
    drawRect(fb, x + 5, y - 2, 4, 2, COL(16, 16, 18));

    // Floating HP bar underneath player
    int barW = 14;
    int fillW = (hp * barW) / maxHp;
    if (fillW < 0) fillW = 0;
    drawRect(fb, x - 7, y + 10, barW, 3, COL(4, 2, 2));
    drawRect(fb, x - 7, y + 10, fillW, 3, COL(28, 6, 6));
}

// Draw alien bug enemy (dark purple carapace + red legs + glowing eye)
static void drawEnemy(u16* fb, int x, int y, int flash) {
    // Shadow
    drawRect(fb, x - 5, y + 4, 10, 3, COL(3, 3, 2));

    u16 shell = flash ? COL(31, 31, 31) : COL(14, 6, 18);
    u16 trim  = flash ? COL(31, 20, 20) : COL(22, 6, 8);
    u16 eye   = COL(14, 28, 31);

    // Body / carapace
    drawRect(fb, x - 5, y - 4, 10, 7, shell);
    drawRect(fb, x - 4, y - 5, 8, 2, COL(9, 4, 14));
    // Red claws / legs
    drawRect(fb, x - 6, y - 1, 2,
