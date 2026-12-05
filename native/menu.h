#ifndef P5_LAUNCHER_MENU_H
#define P5_LAUNCHER_MENU_H

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    int selected;
    int count;
} Menu;

/* Initialize the menu with a valid starting item. */
void menu_init(Menu *menu, int count, int initial);

/* Move by delta items, wrapping at either end. Returns 1 if selection changed. */
int menu_move(Menu *menu, int delta);

#ifdef __cplusplus
}
#endif

#endif
