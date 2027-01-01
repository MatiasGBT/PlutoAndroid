// The game stopped while its app is not on the screen: see recomp_set_paused.
#pragma once

bool game_paused();
// Holds this thread until the game goes on. Returns at once if it is not paused.
void wait_while_paused();
