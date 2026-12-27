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
