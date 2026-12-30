#pragma once
#include <stdbool.h>
void face_start(void);
void face_live(bool on);          // conversation started or ended
void face_heard_user(void);       // the user finished saying something
void face_interrupted(void);
void face_speaker(int peak);       // how loud the speaker is right now, 0..32767
