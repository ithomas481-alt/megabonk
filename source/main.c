#include <nds.h>
#include <calico.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

#define SCR_W 256
#define SCR_H 192

// 16-bit DS bitmap color macro for the bottom screen (BIT 15 = opaque)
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

// Block Colors (RGB5 0..31)
typedef struct {
    u8 tr, tg, tb; // top
    u8 sr, sg, sb; // side
    u8 dr, dg, db; // dark side
    u16 uiCol;     // bottom screen swatch
    const char *name;
} BlockDef;

static const BlockDef BLOCKS[BLK_COUNT] = {
    {  0,  0,  0,   0,  0,  0,   0,  0,  0, 0,               "AIR"   },
    { 10, 25,  9,   8, 19,  7,   6, 14,  5, COL(10, 25,  9), "GRASS" },
    { 17, 11,  5,  14,  9,  4,  10,  6,  3, COL(17, 11,  5), "DIRT"  },
    { 20, 20, 21,  16, 16, 17,  12, 12, 13, COL(20, 20, 21), "STONE" },
    { 21, 15,  8,  17, 12,  6,  13,  9,  4, COL(21, 15,  8), "WOOD"  },
    { 23,  8,  7,  19,  6,  5,  14,  4,  4, COL(23,  8,  7), "BRICK" },
    { 17, 27, 31,  13, 22, 27,  10, 18, 22, COL(17, 27, 31), "GLASS" },
};

// Bottom screen offscreen buffer
static u16 subBuf[SCR_W * SCR_H];
static u16 *vramSub = NULL;

static u8 world[MAP_X][MAP_Y][MAP_Z];
static bool subDirty = true;
static int frameCount = 0;

// Player state (eye height = py)
static float px = 8.5f, py = 4.6f, pz = 10.5f;
static float yaw = 3.14159f; // radians (facing -Z toward the hut)
static float pitch = 0.0f;   // radians (-1.1..+1.1)
static float bobPhase = 0.0f;
static float bobOffset = 0.0f;
static int selectedBlock = BLK_GRASS;

static int targetX = -1, targetY = -1, targetZ = -1;
static int placeX = -1, placeY = -1, placeZ = -1;

// Simple 3x5 bitmap font for bottom screen UI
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

static inline u8 getBlock(int x, int y, int z) {
    if (x < 0 || x >= MAP_X || y < 0 || y >= MAP_Y || z < 0 || z >= MAP_Z)
        return BLK_AIR;
    return world[x][y][z];
}

static bool canMoveTo(float nx, float nz) {
    const float margin = 0.25f;
    if (nx < 0.5f || nx > MAP_X - 0.5f || nz < 0.5f || nz > MAP_Z - 0.5f)
        return false;
    int ey = (int)py;
    int fy = (int)(py - 0.8f);
    int xs[2] = { (int)(nx - margin), (int)(nx + margin) };
    int zs[2] = { (int)(nz - margin), (int)(nz + margin) };
    for (int i = 0; i < 2; i++) {
        for (int j = 0; j < 2; j++) {
            if (getBlock(xs[i], ey, zs[j]) != BLK_AIR) return false;
            if (fy >= 0 && fy != ey && getBlock(xs[i], fy, zs[j]) != BLK_AIR) return false;
        }
    }
    return true;
}

static void generateWorld(void) {
    memset(world, BLK_AIR, sizeof(world));
    for (int x = 0; x < MAP_X; x++) {
        for (int z = 0; z < MAP_Z; z++) {
            world[x][0][z] = BLK_STONE;
            world[x][1][z] = BLK_DIRT;
            world[x][2][z] = BLK_GRASS;
        }
    }
    // Starter brick & wood hut sitting cleanly on the flat ground
    for (int x = 6; x <= 10; x++) {
        for (int z = 2; z <= 5; z++) {
            if (x == 6 || x == 10 || z == 2 || z == 5) {
                world[x][3][z] = BLK_BRICK;
                world[x][4][z] = BLK_WOOD;
                if (x == 8 && z == 5) {
                    world[x][3][z] = BLK_AIR;
                    world[x][4][z] = BLK_AIR;
                }
            }
            world[x][5][z] = BLK_WOOD;
        }
    }
    px = 8.5f; py = 4.6f; pz = 10.5f;
    yaw = 3.14159f; pitch = 0.0f;
    bobPhase = 0.0f; bobOffset = 0.0f;
    subDirty = true;
}

// 3D ray march from camera eye to find targeted block & placement spot
static void updateTargetBlock(void) {
    float cp = cosf(pitch);
    float dx = sinf(yaw) * cp;
    float dy = sinf(pitch);
    float dz = cosf(yaw) * cp;

    targetX = targetY = targetZ = -1;
    placeX = placeY = placeZ = -1;

    int lastX = (int)px, lastY = (int)py, lastZ = (int)pz;
    for (float t = 0.2f; t <= 6.0f; t += 0.08f) {
        int bx = (int)floorf(px + dx * t);
        int by = (int)floorf((py + bobOffset) + dy * t);
        int bz = (int)floorf(pz + dz * t);
        if (bx < 0 || bx >= MAP_X || by < 0 || by >= MAP_Y || bz < 0 || bz >= MAP_Z)
            break;
        if (world[bx][by][bz] != BLK_AIR) {
            targetX = bx; targetY = by; targetZ = bz;
            placeX = lastX; placeY = lastY; placeZ = lastZ;
            return;
        }
        lastX = bx; lastY = by; lastZ = bz;
    }
}

// Draw only exposed faces of each 1x1x1 cube using DS hardware 3D
static void render3D(void) {
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    gluPerspective(65, 256.0 / 192.0, 0.1, 40.0);

    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();

    float cp = cosf(pitch);
    float eyeY = py + bobOffset;
    float lookX = sinf(yaw) * cp;
    float lookY = sinf(pitch);
    float lookZ = cosf(yaw) * cp;

    // Camera stays at (0,0,0) and looks along direction vector
    gluLookAt(
        0.0f, 0.0f, 0.0f,
        lookX, lookY, lookZ,
        0.0f, 1.0f, 0.0f
    );

    glPolyFmt(POLY_ALPHA(31) | POLY_CULL_BACK);

    // Unit cube vertices (safe inside v16 range -8.0..+7.999)
    const v16 zero = floattov16(0.0f);
    const v16 one  = floattov16(1.0f);

    for (int x = 0; x < MAP_X; x++) {
        for (int y = 0; y < MAP_Y; y++) {
            for (int z = 0; z < MAP_Z; z++) {
                u8 b = world[x][y][z];
                if (b == BLK_AIR) continue;

                // Quick face check so we don't push matrices for hidden interior blocks
                bool fTop    = (getBlock(x, y + 1, z) == BLK_AIR);
                bool fBottom = (getBlock(x, y - 1, z) == BLK_AIR);
                bool fFront  = (getBlock(x, y, z + 1) == BLK_AIR);
                bool fBack   = (getBlock(x, y, z - 1) == BLK_AIR);
                bool fRight  = (getBlock(x + 1, y, z) == BLK_AIR);
                bool fLeft   = (getBlock(x - 1, y, z) == BLK_AIR);
                if (!fTop && !fBottom && !fFront && !fBack && !fRight && !fLeft) continue;

                bool sel = (x == targetX && y == targetY && z == targetZ);
                const BlockDef *d = &BLOCKS[b];
                u8 tr = sel ? 31 : d->tr, tg = sel ? 31 : d->tg, tb = sel ? 18 : d->tb;
                u8 sr = sel ? 31 : d->sr, sg = sel ? 31 : d->sg, sb = sel ? 18 : d->sb;
                u8 dr = sel ? 28 : d->dr, dg = sel ? 28 : d->dg, db = sel ? 12 : d->db;

                // Translate each block relative to the player camera (avoids v16 overflow!)
                glPushMatrix();
                glTranslatef((float)x - px, (float)y - eyeY, (float)z - pz);

                glBegin(GL_QUADS);
                if (fTop) {
                    glColor3b(tr << 3, tg << 3, tb << 3);
                    glVertex3v16(zero, one,  one);
                    glVertex3v16(one,  one,  one);
                    glVertex3v16(one,  one,  zero);
                    glVertex3v16(zero, one,  zero);
                }
                if (fBottom) {
                    glColor3b(dr << 3, dg << 3, db << 3);
                    glVertex3v16(zero, zero, zero);
                    glVertex3v16(one,  zero, zero);
                    glVertex3v16(one,  zero, one);
                    glVertex3v16(zero, zero, one);
                }
                if (fFront) {
                    glColor3b(sr << 3, sg << 3, sb << 3);
                    glVertex3v16(zero, zero, one);
                    glVertex3v16(one,  zero, one);
                    glVertex3v16(one,  one,  one);
                    glVertex3v16(zero, one,  one);
                }
                if (fBack) {
                    glColor3b(dr << 3, dg << 3, db << 3);
                    glVertex3v16(one,  zero, zero);
                    glVertex3v16(zero, zero, zero);
                    glVertex3v16(zero, one,  zero);
                    glVertex3v16(one,  one,  zero);
                }
                if (fRight) {
                    glColor3b(dr << 3, dg << 3, db << 3);
                    glVertex3v16(one,  zero, one);
                    glVertex3v16(one,  zero, zero);
                    glVertex3v16(one,  one,  zero);
                    glVertex3v16(one,  one,  one);
                }
                if (fLeft) {
                    glColor3b(sr << 3, sg << 3, sb << 3);
                    glVertex3v16(zero, zero, zero);
                    glVertex3v16(zero, zero, one);
                    glVertex3v16(zero, one,  one);
                    glVertex3v16(zero, one,  zero);
                }
                glEnd();
                glPopMatrix(1);
            }
        }
    }

    // Draw crisp 2D crosshair directly in front of the camera via ortho projection
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glOrtho(0, 256, 192, 0, -1, 1);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
    glPolyFmt(POLY_ALPHA(31) | POLY_CULL_NONE);

    int cx = 128, cy = 96;
    glBegin(GL_QUADS);
    glColor3b(255, 255, 255);
    glVertex3v16(cx - 5, cy, 0);
    glVertex3v16(cx + 6, cy, 0);
    glVertex3v16(cx + 6, cy + 1, 0);
    glVertex3v16(cx - 5, cy + 1, 0);
    glVertex3v16(cx, cy - 5, 0);
    glVertex3v16(cx + 1, cy - 5, 0);
    glVertex3v16(cx + 1, cy + 6, 0);
    glVertex3v16(cx, cy + 6, 0);
    glEnd();

    glFlush(0);
}

static void renderSubUI(void) {
    for (int i = 0; i < SCR_W * SCR_H; i++) subBuf[i] = COL(4, 5, 7);

    // Header
    drawRect(subBuf, 0, 0, SCR_W, 20, COL(2, 3, 5));
    drawText(subBuf, 8, 5, "CRAFTDS 3D", COL(12, 28, 12), 2);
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
                    c = BLOCKS[b].uiCol;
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
    drawText(subBuf, 160, 98, BLOCKS[selectedBlock].name, BLOCKS[selectedBlock].uiCol, 1);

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
        drawRect(subBuf, sx + 8, barY + 6, 22, 18, BLOCKS[i].uiCol);
        drawText(subBuf, sx + 4, barY + 29, BLOCKS[i].name, sel ? COL(31, 31, 31) : COL(18, 18, 18), 1);
    }
}

int main(void) {
    // Top screen: Hardware 3D (MODE_0_3D)
    videoSetMode(MODE_0_3D);
    glInit();
    glEnable(GL_ANTIALIAS);
    glClearColor(12, 20, 31, 31); // Sky blue background
    glClearPolyID(63);
    glClearDepth(0x7FFF);
    glViewport(0, 0, 255, 191);

    // Bottom screen: 16-bit bitmap UI
    videoSetModeSub(MODE_5_2D);
    vramSetBankC(VRAM_C_SUB_BG);
    int bgSub = bgInitSub(3, BgType_Bmp16, BgSize_B16_256x256, 0, 0);
    vramSub = bgGetGfxPtr(bgSub);

    generateWorld();

    while (1) {
        scanKeys();
        u32 held = keysHeld();
        u32 down = keysDown();

        if (down & KEY_START) generateWorld();

        float moveSpeed = 0.085f;
        float turnSpeed = 0.055f;
        float pitchSpeed = 0.045f;
        float dirX = sinf(yaw);
        float dirZ = cosf(yaw);
        bool moving = false;

        if (held & KEY_L) {
            // Look mode while holding L
            if (held & KEY_LEFT)  { yaw -= turnSpeed; subDirty = true; }
            if (held & KEY_RIGHT) { yaw += turnSpeed; subDirty = true; }
            if (held & KEY_UP)    { pitch += pitchSpeed; if (pitch > 1.1f) pitch = 1.1f; }
            if (held & KEY_DOWN)  { pitch -= pitchSpeed; if (pitch < -1.1f) pitch = -1.1f; }
        } else {
            // Move mode (forward/back + strafe) with collision sliding
            float dx = 0.0f, dz = 0.0f;
            if (held & KEY_UP)    { dx += dirX * moveSpeed; dz += dirZ * moveSpeed; }
            if (held & KEY_DOWN)  { dx -= dirX * moveSpeed; dz -= dirZ * moveSpeed; }
            if (held & KEY_LEFT)  { dx -= dirZ * moveSpeed; dz += dirX * moveSpeed; }
            if (held & KEY_RIGHT) { dx += dirZ * moveSpeed; dz -= dirX * moveSpeed; }

            if (dx != 0.0f || dz != 0.0f) {
                if (canMoveTo(px + dx, pz)) { px += dx; moving = true; subDirty = true; }
                if (canMoveTo(px, pz + dz)) { pz += dz; moving = true; subDirty = true; }
            }
        }

        // Smooth movement bobble
        if (moving) {
            bobPhase += 0.25f;
            bobOffset = sinf(bobPhase) * 0.05f;
        } else {
            bobOffset *= 0.80f;
            if (fabsf(bobOffset) < 0.002f) bobOffset = 0.0f;
        }

        // Height adjust
        if (down & KEY_X) { if (py < MAP_Y - 0.5f) py += 1.0f; }
        if (down & KEY_Y) { if (py > 1.5f) py -= 1.0f; }

        updateTargetBlock();

        // Mine (B) & Place (A)
        if ((down & KEY_B) && targetX >= 0) {
            world[targetX][targetY][targetZ] = BLK_AIR;
            subDirty = true;
        }
        if ((down & KEY_A) && placeX >= 0 && placeX < MAP_X && placeY >= 0 && placeY < MAP_Y && placeZ >= 0 && placeZ < MAP_Z) {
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
            DC_FlushRange(subBuf, sizeof(subBuf));
            swiWaitForVBlank();
            dmaCopy(subBuf, vramSub, sizeof(subBuf));
            subDirty = false;
        } else {
            swiWaitForVBlank();
        }
    }

    return 0;
}
