#include <nds.h>
#include <calico.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

#define SCR_W 256
#define SCR_H 192

// 16-bit DS bitmap color macro (BIT 15 = opaque)
#define COL(r, g, b) (RGB15((r), (g), (b)) | BIT(15))

// World dimensions (16x16 grid, 8 blocks tall)
#define MAP_X 16
#define MAP_Z 16
#define MAP_Y 8

// Block IDs
enum {
    BLK_AIR = 0,
    BLK_GRASS,
    BLK_DIRT,
    BLK_STONE,
    BLK_WOOD,
    BLK_BRICK,
    BLK_GLASS,
    BLK_COUNT
};

// Block Colors (Top / Side / Dark Side for shading)
typedef struct {
    u16 sideLight;
    u16 sideDark;
    u16 top;
    const char *name;
} BlockDef;

static const BlockDef BLOCKS[BLK_COUNT] = {
    { 0,               0,               0,               "AIR"   },
    { COL(10, 22, 8),  COL(7, 16, 5),   COL(12, 26, 10), "GRASS" },
    { COL(16, 10, 5),  COL(11, 7, 3),   COL(18, 12, 6),  "DIRT"  },
    { COL(18, 18, 19), COL(12, 12, 13), COL(21, 21, 22), "STONE" },
    { COL(19, 13, 6),  COL(14, 9, 4),   COL(22, 16, 9),  "WOOD"  },
    { COL(22, 8, 7),   COL(16, 5, 4),   COL(24, 10, 8),  "BRICK" },
    { COL(14, 24, 29), COL(10, 19, 24), COL(18, 28, 31), "GLASS" },
};

// Offscreen buffers
static u16 topBuf[SCR_W * SCR_H];
static u16 subBuf[SCR_W * SCR_H];
static u16 *vramTop = NULL;
static u16 *vramSub = NULL;

static u8 world[MAP_X][MAP_Y][MAP_Z];
static bool subDirty = true;
static int frameCount = 0;

// Player state
static float px = 8.5f, py = 3.2f, pz = 8.5f;
static float yaw = 0.0f;    // left/right look angle (radians)
static float pitch = 0.0f;  // up/down look offset (pixels)
static int selectedBlock = BLK_GRASS;
static int targetX = -1, targetY = -1, targetZ = -1;
static int placeX = -1, placeY = -1, placeZ = -1;

// Simple 3x5 bitmap font
static const u8 FONT_3X5[36][5] = {
    {7,5,5,5,7},{2,6,2,2,7},{7,1,7,4,7},{7,1,7,1,7},{5,5,7,1,1}, // 0-4
    {7,4,7,1,7},{7,4,7,5,7},{7,1,2,2,2},{7,5,7,5,7},{7,5,7,1,7}, // 5-9
    {2,5,7,5,5},{6,5,6,5,6},{7,4,4,4,7},{6,5,5,5,6},{7,4,6,4,7}, // A-E
    {7,4,6,4,4},{7,4,5,5,7},{5,5,7,5,5},{7,2,2,2,7},{1,1,1,5,7}, // F-J
    {5,5,6,5,5},{4,4,4,4,7},{5,7,7,5,5},{5,7,7,7,5},{7,5,5,5,7}, // K-O
    {7,5,7,4,4},{7,5,5,7,3},{7,5,6,5,5},{7,4,7,1,7},{7,2,2,2,2}, // P-T
    {5,5,5,5,7},{5,5,5,5,2},{5,5,7,7,5},{5,5,2,5,5},{5,5,2,2,2}, // U-Y
    {7,1,2,4,7}                                                  // Z
};

static inline void putPixel(u16 *buf, int x, int y, u16 c) {
    if ((unsigned)x < SCR_W && (unsigned)y < SCR_H)
        buf[y * SCR_W + x] = c;
}

static void drawRect(u16 *buf, int x, int y, int w, int h, u16 c) {
    for (int j = 0; j < h; j++) {
        int yy = y + j;
        if (yy < 0 || yy >= SCR_H) continue;
        for (int i = 0; i < w; i++) {
            int xx = x + i;
            if (xx >= 0 && xx < SCR_W)
                buf[yy * SCR_W + xx] = c;
        }
    }
}

static void drawChar(u16 *buf, int x, int y, char ch, u16 c, int scale) {
    int idx = -1;
    if (ch >= '0' && ch <= '9') idx = ch - '0';
    else if (ch >= 'A' && ch <= 'Z') idx = 10 + (ch - 'A');
    else if (ch >= 'a' && ch <= 'z') idx = 10 + (ch - 'a');
    if (idx < 0) return;
    for (int r = 0; r < 5; r++) {
        u8 row = FONT_3X5[idx][r];
        for (int col = 0; col < 3; col++) {
            if (row & (1 << (2 - col))) {
                drawRect(buf, x + col * scale, y + r * scale, scale, scale, c);
            }
        }
    }
}

static void drawText(u16 *buf, int x, int y, const char *s, u16 c, int scale) {
    while (*s) {
        if (*s != ' ')
            drawChar(buf, x, y, *s, c, scale);
        x += 4 * scale;
        s++;
    }
}

static void generateWorld(void) {
    memset(world, BLK_AIR, sizeof(world));
    for (int x = 0; x < MAP_X; x++) {
        for (int z = 0; z < MAP_Z; z++) {
            int h = 2;
            if (x < 4 || z < 4 || x > 12 || z > 12) h = 3;
            if ((x + z) % 7 == 0 && h < 3) h = 3;
            for (int y = 0; y < h; y++) {
                if (y == 0) world[x][y][z] = BLK_STONE;
                else if (y == h - 1) world[x][y][z] = BLK_GRASS;
                else world[x][y][z] = BLK_DIRT;
            }
        }
    }
    // Starter wooden/brick hut
    for (int x = 6; x <= 10; x++) {
        for (int z = 2; z <= 5; z++) {
            if (x == 6 || x == 10 || z == 2 || z == 5) {
                world[x][2][z] = BLK_BRICK;
                world[x][3][z] = BLK_WOOD;
                if (x == 8 && z == 5) {
                    world[x][2][z] = BLK_AIR;
                    world[x][3][z] = BLK_AIR;
                }
            }
            world[x][4][z] = BLK_WOOD;
        }
    }
    px = 8.5f; pz = 9.5f; py = 3.2f; yaw = 3.14159f; pitch = 0.0f;
    subDirty = true;
}

static inline u8 getBlock(int x, int y, int z) {
    if (x < 0 || x >= MAP_X || y < 0 || y >= MAP_Y || z < 0 || z >= MAP_Z)
        return BLK_AIR;
    return world[x][y][z];
}

// Fast DDA raycast with true 1x1 block aspect ratio and pitch support
static void render3D(void) {
    int horizon = (SCR_H / 2) + (int)pitch;
    u16 skyTop = COL(8, 16, 29);
    u16 skyBot = COL(18, 25, 31);
    u16 groundCol = COL(8, 14, 7);

    // Fill sky gradient & ground backdrop split at horizon
    for (int y = 0; y < SCR_H; y++) {
        u16 c = (y < horizon)
            ? ((y < horizon / 2) ? skyTop : skyBot)
            : groundCol;
        u16 *row = &topBuf[y * SCR_W];
        for (int x = 0; x < SCR_W; x++) row[x] = c;
    }

    float dirX = sinf(yaw);
    float dirZ = cosf(yaw);
    // 0.666f plane matches the DS 4:3 screen aspect ratio for true 1x1 square blocks
    float planeX = dirZ * 0.666f;
    float planeZ = -dirX * 0.666f;

    // Focal length matched to horizontal FOV so 1 unit wide == 1 unit tall
    float projScale = (float)SCR_H;

    targetX = targetY = targetZ = -1;
    placeX = placeY = placeZ = -1;

    // 128 vertical columns (2px wide each)
    for (int col = 0; col < 128; col++) {
        float camX = 2.0f * col / 128.0f - 1.0f;
        float rdx = dirX + planeX * camX;
        float rdz = dirZ + planeZ * camX;

        int mapX = (int)px;
        int mapZ = (int)pz;

        float deltaDistX = (rdx == 0.0f) ? 1e30f : fabsf(1.0f / rdx);
        float deltaDistZ = (rdz == 0.0f) ? 1e30f : fabsf(1.0f / rdz);

        int stepX, stepZ;
        float sideDistX, sideDistZ;

        if (rdx < 0) { stepX = -1; sideDistX = (px - mapX) * deltaDistX; }
        else         { stepX =  1; sideDistX = (mapX + 1.0f - px) * deltaDistX; }

        if (rdz < 0) { stepZ = -1; sideDistZ = (pz - mapZ) * deltaDistZ; }
        else         { stepZ =  1; sideDistZ = (mapZ + 1.0f - pz) * deltaDistZ; }

        int hit = 0, side = 0;
        int hitY = (int)py;
        int lastX = mapX, lastZ = mapZ;

        for (int step = 0; step < 22; step++) {
            lastX = mapX; lastZ = mapZ;
            if (sideDistX < sideDistZ) {
                sideDistX += deltaDistX;
                mapX += stepX;
                side = 0;
            } else {
                sideDistZ += deltaDistZ;
                mapZ += stepZ;
                side = 1;
            }
            if (mapX < 0 || mapX >= MAP_X || mapZ < 0 || mapZ >= MAP_Z) break;

            int checkY = (int)py;
            // Lower step block (1x1 height directly beneath eye level)
            if (getBlock(mapX, checkY - 1, mapZ) != BLK_AIR && getBlock(mapX, checkY, mapZ) == BLK_AIR) {
                float perp = (side == 0) ? (sideDistX - deltaDistX) : (sideDistZ - deltaDistZ);
                if (perp < 0.1f) perp = 0.1f;
                int lineH = (int)(projScale / perp);
                // Bottom block spans from 0 to +1 below camera eye level
                int y1 = horizon + (int)((py - (float)checkY) * lineH);
                int y2 = y1 + lineH;
                if (y1 < 0) y1 = 0;
                if (y2 >= SCR_H) y2 = SCR_H - 1;
                if (y1 <= y2) {
                    u8 b = getBlock(mapX, checkY - 1, mapZ);
                    u16 bc = (side == 0) ? BLOCKS[b].sideLight : BLOCKS[b].sideDark;
                    for (int y = y1; y <= y2; y++) {
                        topBuf[y * SCR_W + col * 2] = bc;
                        topBuf[y * SCR_W + col * 2 + 1] = bc;
                    }
                }
            }

            if (getBlock(mapX, checkY, mapZ) != BLK_AIR) {
                hit = getBlock(mapX, checkY, mapZ);
                hitY = checkY;
                break;
            }
        }

        if (hit) {
            float perp = (side == 0) ? (sideDistX - deltaDistX) : (sideDistZ - deltaDistZ);
            if (perp < 0.1f) perp = 0.1f;

            if (col == 64 && perp < 6.0f) {
                targetX = mapX; targetY = hitY; targetZ = mapZ;
                placeX = lastX; placeY = hitY; placeZ = lastZ;
            }

            // True 1x1 block vertical span
            int lineH = (int)(projScale / perp);
            int y1 = horizon - lineH / 2;
            int y2 = horizon + lineH / 2;
            if (y1 < 0) y1 = 0;
            if (y2 >= SCR_H) y2 = SCR_H - 1;

            u16 bc = (side == 0) ? BLOCKS[hit].sideLight : BLOCKS[hit].sideDark;
            if (mapX == targetX && hitY == targetY && mapZ == targetZ) {
                bc = COL(31, 31, 20);
            }
            for (int y = y1; y <= y2; y++) {
                u16 pxCol = (y == y1 || y == y2) ? COL(4, 4, 4) : bc;
                topBuf[y * SCR_W + col * 2] = pxCol;
                topBuf[y * SCR_W + col * 2 + 1] = pxCol;
            }
        }
    }

    // Draw crosshair
    drawRect(topBuf, SCR_W / 2 - 4, SCR_H / 2, 9, 1, COL(31, 31, 31));
    drawRect(topBuf, SCR_W / 2, SCR_H / 2 - 4, 1, 9, COL(31, 31, 31));
}

static void renderSubUI(void) {
    for (int i = 0; i < SCR_W * SCR_H; i++) subBuf[i] = COL(4, 5, 7);

    // Header
    drawRect(subBuf, 0, 0, SCR_W, 20, COL(2, 3, 5));
    drawText(subBuf, 8, 5, "CRAFTDS", COL(12, 28, 12), 2);
    drawText(subBuf, 152, 7, "A PLACE B MINE", COL(24, 24, 24), 1);

    // 2D Top-Down Minimap
    int mmX = 12, mmY = 28, cell = 6;
    drawRect(subBuf, mmX - 2, mmY - 2, MAP_X * cell + 4, MAP_Z * cell + 4, COL(12, 12, 14));
    for (int x = 0; x < MAP_X; x++) {
        for (int z = 0; z < MAP_Z; z++) {
            u16 c = COL(2, 4, 3);
            for (int y = MAP_Y - 1; y >= 0; y--) {
                u8 b = world[x][y][z];
                if (b != BLK_AIR) {
                    c = BLOCKS[b].top;
                    break;
                }
            }
            drawRect(subBuf, mmX + x * cell, mmY + z * cell, cell - 1, cell - 1, c);
        }
    }
    int pmmX = mmX + (int)(px * cell);
    int pmmZ = mmY + (int)(pz * cell);
    drawRect(subBuf, pmmX - 2, pmmZ - 2, 4, 4, COL(31, 8, 8));

    // Controls hint panel
    drawRect(subBuf, 120, 28, 124, 96, COL(6, 7, 10));
    drawText(subBuf, 128, 36, "DPAD MOVE",      COL(26, 26, 26), 1);
    drawText(subBuf, 128, 50, "HOLD L LOOK",    COL(20, 28, 28), 1);
    drawText(subBuf, 128, 64, "X Y HEIGHT",     COL(20, 28, 20), 1);
    drawText(subBuf, 128, 78, "START NEW MAP",  COL(28, 22, 12), 1);
    drawText(subBuf, 128, 98, "HOLD:",          COL(18, 18, 20), 1);
    drawText(subBuf, 160, 98, BLOCKS[selectedBlock].name, BLOCKS[selectedBlock].top, 1);

    // Touchable Hotbar
    int barY = 140;
    int slotW = 38;
    int gap = 4;
    int startX = 6;
    for (int i = 1; i < BLK_COUNT; i++) {
        int sx = startX + (i - 1) * (slotW + gap);
        bool sel = (selectedBlock == i);
        drawRect(subBuf, sx - 2, barY - 2, slotW + 4, 42, sel ? COL(31, 31, 10) : COL(9, 10, 12));
        drawRect(subBuf, sx, barY, slotW, 38, COL(3, 4, 6));
        drawRect(subBuf, sx + 8, barY + 6, 22, 18, BLOCKS[i].top);
        drawRect(subBuf, sx + 8, barY + 18, 22, 6, BLOCKS[i].sideDark);
        drawText(subBuf, sx + 4, barY + 29, BLOCKS[i].name, sel ? COL(31, 31, 31) : COL(18, 18, 18), 1);
    }
}

int main(void) {
    videoSetMode(MODE_5_2D);
    videoSetModeSub(MODE_5_2D);

    vramSetBankA(VRAM_A_MAIN_BG);
    vramSetBankC(VRAM_C_SUB_BG);

    int bgMain = bgInit(3, BgType_Bmp16, BgSize_B16_256x256, 0, 0);
    int bgSub  = bgInitSub(3, BgType_Bmp16, BgSize_B16_256x256, 0, 0);

    vramTop = bgGetGfxPtr(bgMain);
    vramSub = bgGetGfxPtr(bgSub);

    generateWorld();

    while (1) {
        scanKeys();
        u32 held = keysHeld();
        u32 down = keysDown();

        if (down & KEY_START) generateWorld();

        float moveSpeed = 0.085f;
        float turnSpeed = 0.055f;
        float pitchSpeed = 3.0f;
        float dirX = sinf(yaw);
        float dirZ = cosf(yaw);

        if (held & KEY_L) {
            // Look mode while holding L
            if (held & KEY_LEFT)  { yaw -= turnSpeed; subDirty = true; }
            if (held & KEY_RIGHT) { yaw += turnSpeed; subDirty = true; }
            if (held & KEY_UP)    { pitch += pitchSpeed; if (pitch > 50.0f) pitch = 50.0f; }
            if (held & KEY_DOWN)  { pitch -= pitchSpeed; if (pitch < -50.0f) pitch = -50.0f; }
        } else {
            // Move mode (forward/back + strafe)
            if (held & KEY_UP)    { px += dirX * moveSpeed; pz += dirZ * moveSpeed; subDirty = true; }
            if (held & KEY_DOWN)  { px -= dirX * moveSpeed; pz -= dirZ * moveSpeed; subDirty = true; }
            if (held & KEY_LEFT)  { px -= dirZ * moveSpeed; pz += dirX * moveSpeed; subDirty = true; }
            if (held & KEY_RIGHT) { px += dirZ * moveSpeed; pz -= dirX * moveSpeed; subDirty = true; }
        }

        // Clamp inside world
        if (px < 0.5f) px = 0.5f;
        if (px > MAP_X - 0.5f) px = MAP_X - 0.5f;
        if (pz < 0.5f) pz = 0.5f;
        if (pz > MAP_Z - 0.5f) pz = MAP_Z - 0.5f;

        // Height adjust
        if (down & KEY_X) { if (py < MAP_Y - 1.2f) py += 1.0f; }
        if (down & KEY_Y) { if (py > 1.2f) py -= 1.0f; }

        // Mine (B) & Place (A)
        if ((down & KEY_B) && targetX >= 0) {
            world[targetX][targetY][targetZ] = BLK_AIR;
            subDirty = true;
        }
        if ((down & KEY_A) && placeX >= 0 && placeX < MAP_X && placeZ >= 0 && placeZ < MAP_Z) {
            if (world[placeX][placeY][placeZ] == BLK_AIR) {
                world[placeX][placeY][placeZ] = (u8)selectedBlock;
                subDirty = true;
            }
        }

        // Touch hotbar on bottom screen
        if (held & KEY_TOUCH) {
            touchPosition touch;
            touchRead(&touch);
            if (touch.py >= 136 && touch.py <= 185) {
                int slot = (touch.px - 6) / 42;
                if (slot >= 0 && slot < (BLK_COUNT - 1)) {
                    selectedBlock = slot + 1;
                    subDirty = true;
                }
            }
        }

        render3D();
        if (subDirty || (++frameCount % 15 == 0)) {
            renderSubUI();
        }

        DC_FlushRange(topBuf, sizeof(topBuf));
        if (subDirty) DC_FlushRange(subBuf, sizeof(subBuf));

        swiWaitForVBlank();
        dmaCopy(topBuf, vramTop, sizeof(topBuf));
        if (subDirty) {
            dmaCopy(subBuf, vramSub, sizeof(subBuf));
            subDirty = false;
        }
    }

    return 0;
}
