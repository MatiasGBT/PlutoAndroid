// Menus of the game: whether one is open, and a finger used as its mouse.
#pragma once

// Once per frame, on the thread of the game that reads the controller.
void game_menu_update();

// Changes the size of the window main has just set, before it uses it.
void game_menu_start();
