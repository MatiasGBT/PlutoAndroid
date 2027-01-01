// TLS block of the game for a new thread, filled from the template of main.
#pragma once
#include "recomp_abi.h"

recomp_tcb *game_tls_create();
void game_tls_destroy(recomp_tcb *block);
