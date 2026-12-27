#include <nds.h>
#include <calico.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

#define SCR_W 256
#define SCR_H 192

// 16-bit DS color macro (BIT 15 = opaque)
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

// Texture IDs
enum {
    TEX_GRASS_TOP = 0,
    TEX_GRASS_SIDE,
    TEX_DIRT,
    TEX_STONE,
    TEX_WOOD,
    TEX_BRICK,
    TEX_GLASS,
    TEX_COUNT
};

// Block metadata
typedef struct {
    int texTop;
    int texSide;
    int texBottom;
    u16 uiCol;
    const char *name;
} BlockDef;

static const BlockDef BLOCKS[BLK_COUNT] = {
    { 0,             0,              0,         0,               "AIR"   },
    { TEX_GRASS_TOP, TEX_GRASS_SIDE, TEX_DIRT,  COL(10, 24,  9), "GRASS" },
    { TEX_DIRT,      TEX_DIRT,       TEX_DIRT,  COL(17, 11,  6), "DIRT"  },
    { TEX_STONE,     TEX_STONE,      TEX_STONE, COL(18, 18, 19), "STONE" },
    { TEX_WOOD,      TEX_WOOD,       TEX_WOOD,  COL(20, 14,  8), "WOOD"  },
    { TEX_BRICK,     TEX_BRICK,      TEX_BRICK, COL(21,  9,  8), "BRICK" },
    { TEX_GLASS,     TEX_GLASS,      TEX_GLASS, COL(16, 26, 30), "GLASS" },
};

static int texIDs[TEX_COUNT];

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
static float handSwing = 0.0f; // 0..1 swing animation timer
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

static inline int hash2d(int x, int y, int seed) {
    int n = x * 374761393 + y * 668265263 + seed * 1442695041;
    n = (n ^ (n >> 13)) * 1274126177;
    return (n ^ (n >> 16)) & 255;
}

// Generate crisp 16x16 Minecraft-style textures into DS texture VRAM
static void generateTextures(void) {
    u16 buf[16 * 16];
    glGenTextures(TEX_COUNT, texIDs);

    // 1. Grass Top
    for (int y = 0; y < 16; y++) {
        for (int x = 0; x < 16; x++) {
            int n = hash2d(x, y, 1) % 6;
            buf[y * 16 + x] = COL(8 + n / 2, 18 + n, 6 + n / 3);
        }
    }
    glBindTexture(0, texIDs[TEX_GRASS_TOP]);
    glTexImage2D(0, 0, GL_RGB, TEXTURE_SIZE_16, TEXTURE_SIZE_16, 0, TEXGEN_TEXCOORD, buf);

    // 2. Dirt
    for (int y = 0; y < 16; y++) {
        for (int x = 0; x < 16; x++) {
            int n = hash2d(x, y, 2) % 5;
            buf[y * 16 + x] = COL(14 + n, 9 + n / 2, 4 + n / 3);
        }
    }
    glBindTexture(0, texIDs[TEX_DIRT]);
    glTexImage2D(0, 0, GL_RGB, TEXTURE_SIZE_16, TEXTURE_SIZE_16, 0, TEXGEN_TEXCOORD, buf);

    // 3. Grass Side (green overhang on top, dirt underneath)
    for (int y = 0; y < 16; y++) {
        for (int x = 0; x < 16; x++) {
            int overhang = 3 + (hash2d(x, 0, 3) % 3);
            if (y < overhang) {
                int n = hash2d(x, y, 1) % 5;
                buf[y * 16 + x] = COL(8 + n / 2, 19 + n, 6 + n / 3);
            } else {
                int n = hash2d(x, y, 2) % 5;
                buf[y * 16 + x] = COL(14 + n, 9 + n / 2, 4 + n / 3);
            }
        }
    }
    glBindTexture(0, texIDs[TEX_GRASS_SIDE]);
    glTexImage2D(0, 0, GL_RGB, TEXTURE_SIZE_16, TEXTURE_SIZE_16, 0, TEXGEN_TEXCOORD, buf);

    // 4. Stone
    for (int y = 0; y < 16; y++) {
        for (int x = 0; x < 16; x++) {
            int n = hash2d(x, y, 4) % 6;
            buf[y * 16 + x] = COL(13 + n, 13 + n, 14 + n);
        }
    }
    glBindTexture(0, texIDs[TEX_STONE]);
    glTexImage2D(0, 0, GL_RGB, TEXTURE_SIZE_16, TEXTURE_SIZE_16, 0, TEXGEN_TEXCOORD, buf);

    // 5. Wood Planks
    for (int y = 0; y < 16; y++) {
        for (int x = 0; x < 16; x++) {
            int n = hash2d(x, y, 5) % 4;
            bool seam = (y % 4 == 0) || ((x == 0 && (y / 4) % 2 == 0) || (x == 8 && (y / 4) % 2 == 1));
            if (seam) buf[y * 16 + x] = COL(11, 7, 3);
            else      buf[y * 16 + x] = COL(18 + n, 13 + n / 2, 7 + n / 3);
        }
    }
    glBindTexture(0, texIDs[TEX_WOOD]);
    glTexImage2D(0, 0, GL_RGB, TEXTURE_SIZE_16, TEXTURE_SIZE_16, 0, TEXGEN_TEXCOORD, buf);

    // 6. Brick
    for (int y = 0; y < 16; y++) {
        for (int x = 0; x < 16; x++) {
            int row = y / 4;
            int offset = (row % 2) ? 4 : 0;
            bool mortar = (y % 4 == 3) || ((x + offset) % 8 == 7);
            if (mortar) {
                buf[y * 16 + x] = COL(21, 20, 19);
            } else {
                int n = hash2d(x, y, 6) % 4;
                buf[y * 16 + x] = COL(19 + n, 7 + n / 2, 6 + n / 2);
            }
        }
    }
    glBindTexture(0, texIDs[TEX_BRICK]);
    glTexImage2D(0, 0, GL_RGB, TEXTURE_SIZE_16, TEXTURE_SIZE_16, 0, TEXGEN_TEXCOORD, buf);

    // 7. Glass
    for (int y = 0; y < 16; y++) {
        for (int x = 0; x < 16; x++) {
            bool border = (x == 0 || x == 15 || y == 0 || y == 15);
            bool shine = (x + y == 6 || x + y == 7 || x + y == 20);
            if (border)     buf[y * 16 + x] = COL(26, 29, 31);
            else if (shine) buf[y * 16 + x] = COL(28, 31, 31);
            else            buf[y * 16 + x] = COL(14, 23, 28);
        }
    }
    glBindTexture(0, texIDs[TEX_GLASS]);
    glTexImage2D(0, 0, GL_RGB, TEXTURE_SIZE_16, TEXTURE_SIZE_16, 0, TEXGEN_TEXCOORD, buf);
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
    bobPhase = 0.0f; bobOffset = 0.0f; handSwing = 0.0f;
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

// Draw first-person Steve hand in the bottom-right corner
static void drawFirstPersonHand(void) {
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glOrtho(0, 256, 192, 0, -1, 1);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
    glBindTexture(0, 0);
    glPolyFmt(POLY_ALPHA(31) | POLY_CULL_NONE);

    // Subtle idle bob + swing arc when mining/placing
    float swingY = -sinf(handSwing * 3.14159f) * 26.0f;
    float swingX = -sinf(handSwing * 3.14159f) * 18.0f;
    float bobY   = bobOffset * 140.0f;

    int hx = 196 + (int)swingX;
    int hy = 128 + (int)swingY + (int)bobY;

    glBegin(GL_QUADS);
    // Light cyan shirt sleeve cuff
    glColor3b(64, 172, 204);
    glVertex3v16(hx + 8,  hy + 44, 0);
    glVertex3v16(hx + 60, hy + 44, 0);
    glVertex3v16(hx + 60, hy + 72, 0);
    glVertex3v16(hx + 8,  hy + 72, 0);

    // Front skin face
    glColor3b(208, 152, 112);
    glVertex3v16(hx,      hy,      0);
    glVertex3v16(hx + 42, hy,      0);
    glVertex3v16(hx + 42, hy + 48, 0);
    glVertex3v16(hx,      hy + 48, 0);

    // Shaded right edge for 3D block feel
    glColor3b(168, 116, 82);
    glVertex3v16(hx + 42, hy,      0);
    glVertex3v16(hx + 56, hy + 10, 0);
    glVertex3v16(hx + 56, hy + 50, 0);
    glVertex3v16(hx + 42, hy + 48, 0);
    glEnd();
}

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

    gluLookAt(
        0.0f, 0.0f, 0.0f,
        lookX, lookY, lookZ,
        0.0f, 1.0f, 0.0f
    );

    glPolyFmt(POLY_ALPHA(31) | POLY_CULL_BACK);

    const v16 zero = floattov16(0.0f);
    const v16 one  = floattov16(1.0f);
    const t16 uv0  = inttot16(0);
    const t16 uv1  = inttot16(16);

    for (int x = 0; x < MAP_X; x++) {
        for (int y = 0; y < MAP_Y; y++) {
            for (int z = 0; z < MAP_Z; z++) {
                u8 b = world[x][y][z];
                if (b == BLK_AIR) continue;

                bool fTop    = (getBlock(x, y + 1, z) == BLK_AIR);
                bool fBottom = (getBlock(x, y - 1, z) == BLK_AIR);
                bool fFront  = (getBlock(x, y, z + 1) == BLK_AIR);
                bool fBack   = (getBlock(x, y, z - 1) == BLK_AIR);
                bool fRight  = (getBlock(x + 1, y, z) == BLK_AIR);
                bool fLeft   = (getBlock(x - 1, y, z) == BLK_AIR);
                if (!fTop && !fBottom && !fFront && !fBack && !fRight && !fLeft) continue;

                bool sel = (x == targetX && y == targetY && z == targetZ);
                const BlockDef *d = &BLOCKS[b];
                u8 lightTop  = sel ? 255 : 255;
                u8 lightSide = sel ? 255 : 210;
                u8 lightDark = sel ? 230 : 165;
                u8 blueTint  = sel ? 150 : 255;

                glPushMatrix();
                glTranslatef((float)x - px, (float)y - eyeY, (float)z - pz);

                if (fTop) {
                    glBindTexture(0, texIDs[d->texTop]);
                    glBegin(GL_QUADS);
                    glColor3b(lightTop, lightTop, sel ? blueTint : lightTop);
                    glTexCoord2t16(uv0, uv1); glVertex3v16(zero, one,  one);
                    glTexCoord2t16(uv1, uv1); glVertex3v16(one,  one,  one);
                    glTexCoord2t16(uv1, uv0); glVertex3v16(one,  one,  zero);
                    glTexCoord2t16(uv0, uv0); glVertex3v16(zero, one,  zero);
                    glEnd();
                }
                if (fBottom) {
                    glBindTexture(0, texIDs[d->texBottom]);
                    glBegin(GL_QUADS);
                    glColor3b(lightDark, lightDark, sel ? blueTint : lightDark);
                    glTexCoord2t16(uv0, uv0); glVertex3v16(zero, zero, zero);
                    glTexCoord2t16(uv1, uv0); glVertex3v16(one,  zero, zero);
                    glTexCoord2t16(uv1, uv1); glVertex3v16(one,  zero, one);
                    glTexCoord2t16(uv0, uv1); glVertex3v16(zero, zero, one);
                    glEnd();
                }
                if (fFront) {
                    glBindTexture(0, texIDs[d->texSide]);
                    glBegin(GL_QUADS);
                    glColor3b(lightSide, lightSide, sel ? blueTint : lightSide);
                    glTexCoord2t16(uv0, uv1); glVertex3v16(zero, zero, one);
                    glTexCoord2t16(uv1, uv1); glVertex3v16(one,  zero, one);
                    glTexCoord2t16(uv1, uv0); glVertex3v16(one,  one,  one);
                    glTexCoord2t16(uv0, uv0); glVertex3v16(zero, one,  one);
                    glEnd();
                }
                if (fBack) {
                    glBindTexture(0, texIDs[d->texSide]);
                    glBegin(GL_QUADS);
                    glColor3b(lightDark, lightDark, sel ? blueTint : lightDark);
                    glTexCoord2t16(uv0, uv1); glVertex3v16(one,  zero, zero);
                    glTexCoord2t16(uv1, uv1); glVertex3v16(zero, zero, zero);
                    glTexCoord2t16(uv1, uv0); glVertex3v16(zero, one,  zero);
                    glTexCoord2t16(uv0, uv0); glVertex3v16(one,  one,  zero);
                    glEnd();
                }
                if (fRight) {
                    glBindTexture(0, texIDs[d->texSide]);
                    glBegin(GL_QUADS);
                    glColor3b(lightDark, lightDark, sel ? blueTint : lightDark);
                    glTexCoord2t16(uv0, uv1); glVertex3v16(one,  zero, one);
                    glTexCoord2t16(uv1, uv1); glVertex3v16(one,  zero, zero);
                    glTexCoord2t16(uv1, uv0); glVertex3v16(one,  one,  zero);
                    glTexCoord2t16(uv0, uv0); glVertex3v16(one,  one,  one);
                    glEnd();
                }
                if (fLeft) {
                    glBindTexture(0, texIDs[d->texSide]);
                    glBegin(GL_QUADS);
                    glColor3b(lightSide, lightSide, sel ? blueTint : lightSide);
                    glTexCoord2t16(uv0, uv1); glVertex3v16(zero, zero, zero);
                    glTexCoord2t16(uv1, uv1); glVertex3v16(zero, zero, one);
                    glTexCoord2t16(uv1, uv0); glVertex3v16(zero, one,  one);
                    glTexCoord2t16(uv0, uv0); glVertex3v16(zero, one,  zero);
                    glEnd();
                }

                glPopMatrix(1);
            }
        }
    }

    // Draw first-person hand
    drawFirstPersonHand();

    // Draw crisp 2D crosshair centered on screen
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
    // Enable VRAM Bank A for 3D textures
    vramSetBankA(VRAM_A_TEXTURE);

    // Top screen: Hardware 3D (MODE_0_3D)
    videoSetMode(MODE_0_3D);
    glInit();
    glEnable(GL_TEXTURE_2D);
    glEnable(GL_ANTIALIAS);
    glClearColor(12, 20, 31, 31); // Sky blue
    glClearPolyID(63);
    glClearDepth(0x7FFF);
    glViewport(0, 0, 255, 191);

    generateTextures();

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
            // Fixed look controls (LEFT turns left, RIGHT turns right)
            if (held & KEY_LEFT)  { yaw += turnSpeed; subDirty = true; }
            if (held & KEY_RIGHT) { yaw -= turnSpeed; subDirty = true; }
            if (held & KEY_UP)    { pitch += pitchSpeed; if (pitch > 1.1f) pitch = 1.1f; }
            if (held & KEY_DOWN)  { pitch -= pitchSpeed; if (pitch < -1.1f) pitch = -1.1f; }
        } else {
            // Move mode (forward/back + strafe) with collision sliding
            float dx = 0.0f, dz = 0.0f;
            if (held & KEY_UP)    { dx += dirX * moveSpeed; dz += dirZ * moveSpeed; }
            if (held & KEY_DOWN)  { dx -= dirX * moveSpeed; dz -= dirZ * moveSpeed; }
            if (held & KEY_LEFT)  { dx += dirZ * moveSpeed; dz -= dirX * moveSpeed; }
            if (held & KEY_RIGHT) { dx -= dirZ * moveSpeed; dz += dirX * moveSpeed; }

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

        // Advance hand swing animation
        if (handSwing > 0.0f) {
            handSwing += 0.14f;
            if (handSwing >= 1.0f) handSwing = 0.0f;
        }

        // Height adjust
        if (down & KEY_X) { if (py < MAP_Y - 0.5f) py += 1.0f; }
        if (down & KEY_Y) { if (py > 1.5f) py -= 1.0f; }

        updateTargetBlock();

        // Mine (B) & Place (A) — both trigger hand swing
        if (down & KEY_B) {
            handSwing = 0.01f;
            if (targetX >= 0) {
                world[targetX][targetY][targetZ] = BLK_AIR;
                subDirty = true;
            }
        }
        if (down & KEY_A) {
            handSwing = 0.01f;
            if (placeX >= 0 && placeX < MAP_X && placeY >= 0 && placeY < MAP_Y && placeZ >= 0 && placeZ < MAP_Z) {
                if (world[placeX][placeY][placeZ] == BLK_AIR) {
                    world[placeX][placeY][placeZ] = (u8)selectedBlock;
                    subDirty = true;
                }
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
