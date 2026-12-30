#pragma once
#include <stdbool.h>
#define VOLUME_STEPS 10
void controls_start(void);        // call once the screen and saved settings are ready
bool controls_paused(void);
int volume_showing(void);         // level to draw right after a tap, or -1
bool session_over(void);          // in main.c: no conversation is running
