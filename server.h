#pragma once
enum { CC_VOLUME = 16, CC_MUTE = 17, CC_MIC = 18, CC_ALIVE = 19 };
// Provided by the platform: send one control change to Mixxx.
void pilot_send_cc(int cc, int value);
// Called by the platform for each control change received from Mixxx.
void pilot_receive_cc(int cc, int value);
// Starts the web server in the background. Returns 0, or errno.
int pilot_start(int port, const char* key);
