#include "menu.h"

void menu_init(Menu *menu, int count, int initial)
{
    if (!menu) return;
    if (count < 1) count = 1;
    if (initial < 0) initial = 0;
    if (initial >= count) initial = count - 1;
    menu->count = count;
    menu->selected = initial;
}

int menu_move(Menu *menu, int delta)
{
    int next;
    if (!menu || menu->count < 1 || delta == 0) return 0;

    next = (menu->selected + delta) % menu->count;
    if (next < 0) next += menu->count;
    if (next == menu->selected) return 0;

    menu->selected = next;
    return 1;
}
