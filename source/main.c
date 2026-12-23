#include <nds.h>
#include <stdio.h>
#include <stdlib.h>

typedef struct {
    int x, y;
    int alive;
} Entity;

int main(void) {
    // Set up simple text/console graphics on the top screen
    consoleDemoInit();

    int px = 15, py = 11;   // Player position (text grid 32x24)
    int hp = 5, xp = 0, level = 1;
    int bonk_timer = 0;

    Entity enemies[5];
    for (int i = 0; i < 5; i++) {
        enemies[i].x = rand() % 30 + 1;
        enemies[i].y = rand() % 20 + 2;
        enemies[i].alive = 1;
    }

    int frame = 0;

    while (1) {
        swiWaitForVBlank();
        scanKeys();
        u16 held = keysHeld();
        u16 down = keysDown();
        frame++;

        // Move player with D-pad (every 4 frames so it's controllable)
        if (frame % 4 == 0) {
            if ((held & KEY_UP) && py > 2) py--;
            if ((held & KEY_DOWN) && py < 22) py++;
            if ((held & KEY_LEFT) && px > 1) px--;
            if ((held & KEY_RIGHT) && px < 30) px++;
        }

        // Press A to BONK nearby enemies
        if (down & KEY_A) {
            bonk_timer = 10;
            for (int i = 0; i < 5; i++) {
                if (!enemies[i].alive) continue;
                int dx = abs(enemies[i].x - px);
                int dy = abs(enemies[i].y - py);
                if (dx <= 2 && dy <= 2) {
                    enemies[i].alive = 0;
                    xp++;
                    if (xp >= level * 3) {
                        level++;
                        xp = 0;
                    }
                    // Respawn enemy at edge
                    enemies[i].x = (rand() % 2) ? 1 : 30;
                    enemies[i].y = rand() % 20 + 2;
                    enemies[i].alive = 1;
                }
            }
        }

        // Enemies chase player slowly
        if (frame % 25 == 0) {
            for (int i = 0; i < 5; i++) {
                if (!enemies[i].alive) continue;
                if (enemies[i].x < px) enemies[i].x++;
                else if (enemies[i].x > px) enemies[i].x--;
                if (enemies[i].y < py) enemies[i].y++;
                else if (enemies[i].y > py) enemies[i].y--;

                if (enemies[i].x == px && enemies[i].y == py) {
                    hp--;
                    if (hp <= 0) hp = 5; // Simple reset for now
                }
            }
        }

        if (bonk_timer > 0) bonk_timer--;

        // Draw screen
        consoleClear();
        printf("HP:%d  XP:%d  LVL:%d  (A=BONK)\n", hp, xp, level);
        printf("--------------------------------");

        for (int i = 0; i < 5; i++) {
            if (enemies[i].alive) {
                printf("\x1b[%d;%dHE", enemies[i].y, enemies[i].x);
            }
        }

        // Show player and BONK ring
        printf("\x1b[%d;%dH%c", py, px, bonk_timer > 0 ? '*' : '@');
    }

    return 0;
}
