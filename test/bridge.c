#include "../server.h"
#include <stdio.h>
#include <unistd.h>
void pilot_send_cc(int c, int v) { printf("%d %d\n", c, v); fflush(stdout); }
int main(void) { int c, v; if (pilot_start(8765, "123456")) return 1; while (scanf("%d %d", &c, &v) == 2) pilot_receive_cc(c, v); return 0; }
