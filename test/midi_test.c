// Plays the role of Mixxx on the virtual MIDI ports, both directions.
#include <CoreMIDI/CoreMIDI.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
static volatile int got = -1;
static void rd(const MIDIPacketList* l, void* a, void* b) {
    const MIDIPacket* p = &l->packet[0];
    if (p->length >= 3 && p->data[0] == 0xB0 && p->data[1] == 16) got = p->data[2];
}
static int is_pilot(MIDIEndpointRef e) {
    CFStringRef n = NULL;
    MIDIObjectGetStringProperty(e, kMIDIPropertyName, &n);
    return n && CFStringCompare(n, CFSTR("Mixxx Pilot"), 0) == 0;
}
int main(int c, char** v) {
    MIDIClientRef cl;
    MIDIPortRef in, out;
    MIDIEndpointRef s = 0, d = 0;
    if (MIDIClientCreate(CFSTR("t"), NULL, NULL, &cl) != noErr) return 2;
    MIDIInputPortCreate(cl, CFSTR("i"), rd, NULL, &in);
    MIDIOutputPortCreate(cl, CFSTR("o"), &out);
    for (ItemCount i = 0; i < MIDIGetNumberOfSources(); i++) if (is_pilot(MIDIGetSource(i))) s = MIDIGetSource(i);
    for (ItemCount i = 0; i < MIDIGetNumberOfDestinations(); i++) if (is_pilot(MIDIGetDestination(i))) d = MIDIGetDestination(i);
    if (!s || !d) { puts("ports missing"); return 3; }
    MIDIPortConnectSource(in, s, NULL);
    char cmd[256];
    snprintf(cmd, sizeof cmd, "curl -sf -H 'X-Key: %s' -d v=77 http://127.0.0.1:8765/c", v[1]);
    if (system(cmd)) return 4;
    sleep(1);
    if (got != 77) { printf("got %d\n", got); return 5; }
    Byte buf[64], m[3] = {0xB0, 16, 42};
    MIDIPacketList* l = (MIDIPacketList*)buf;
    MIDIPacketListAdd(l, sizeof buf, MIDIPacketListInit(l), 0, 3, m);
    MIDISend(out, d, l);
    sleep(1);
    snprintf(cmd, sizeof cmd, "curl -sf -H 'X-Key: %s' http://127.0.0.1:8765/s | tee /dev/stderr | grep -q '\"v\":42.*\"ok\":1'", v[1]);
    if (system(cmd)) return 6;
    puts("\nMIDI both ways OK");
    return 0;
}
