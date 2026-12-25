#import <AppKit/AppKit.h>
#import <CoreMIDI/CoreMIDI.h>
#include <arpa/inet.h>
#include <ifaddrs.h>
#include <net/if.h>
#include "server.h"

static const int kPort = 8765;
static MIDIEndpointRef g_source;

void pilot_send_cc(int cc, int value) {
    Byte msg[3] = {0xB0, (Byte)cc, (Byte)value};
    Byte buf[128];
    MIDIPacketList* list = (MIDIPacketList*)buf;
    MIDIPacket* p = MIDIPacketListInit(list);
    p = MIDIPacketListAdd(list, sizeof buf, p, 0, sizeof msg, msg);
    if (p) MIDIReceived(g_source, list);
}

static void onMidi(const MIDIPacketList* list, void* ref, void* src) {
    const MIDIPacket* p = &list->packet[0];
    for (UInt32 i = 0; i < list->numPackets; i++) {
        for (int b = 0; b + 2 < p->length; b++) {
            if (p->data[b] == 0xB0 && p->data[b + 1] < 128 && p->data[b + 2] < 128) {
                pilot_receive_cc(p->data[b + 1], p->data[b + 2]);
                b += 2;
            }
        }
        p = MIDIPacketNext(p);
    }
}

static NSArray<NSString*>* addresses(void) {
    NSMutableArray* out = [NSMutableArray array];
    struct ifaddrs *all = NULL, *i;
    if (getifaddrs(&all) != 0) return out;
    for (i = all; i; i = i->ifa_next) {
        if (!i->ifa_addr || i->ifa_addr->sa_family != AF_INET) continue;
        if ((i->ifa_flags & IFF_LOOPBACK) || !(i->ifa_flags & IFF_UP)) continue;
        if (strncmp(i->ifa_name, "en", 2) != 0) continue;
        char ip[INET_ADDRSTRLEN];
        inet_ntop(AF_INET, &((struct sockaddr_in*)i->ifa_addr)->sin_addr, ip, sizeof ip);
        if (strncmp(ip, "169.254.", 8) != 0) [out addObject:@(ip)];
    }
    freeifaddrs(all);
    return out;
}

@interface Pilot : NSObject <NSApplicationDelegate, NSMenuDelegate>
@property(strong) NSStatusItem* item;
@property(strong) NSString* key;
@property(strong) id activity;
@end

@implementation Pilot
- (void)fail:(NSString*)text {
    NSAlert* a = [NSAlert new];
    a.messageText = @"Mixxx Pilot";
    a.informativeText = text;
    [NSApp activateIgnoringOtherApps:YES];
    [a runModal];
    [NSApp terminate:nil];
}
- (void)applicationDidFinishLaunching:(NSNotification*)n {
    NSUserDefaults* d = NSUserDefaults.standardUserDefaults;
    self.key = [d stringForKey:@"key"];
    if (self.key.length != 6) {
        self.key = [NSString stringWithFormat:@"%06u", arc4random_uniform(1000000)];
        [d setObject:self.key forKey:@"key"];
    }
    MIDIClientRef client = 0;
    MIDIEndpointRef dest = 0;
    if (MIDIClientCreate(CFSTR("Mixxx Pilot"), NULL, NULL, &client) != noErr ||
            MIDISourceCreate(client, CFSTR("Mixxx Pilot"), &g_source) != noErr ||
            MIDIDestinationCreate(client, CFSTR("Mixxx Pilot"), onMidi, NULL, &dest) != noErr) {
        [self fail:@"Nie udało się utworzyć portu MIDI."];
        return;
    }
    MIDIObjectSetIntegerProperty(g_source, kMIDIPropertyUniqueID, 0x4D585031);
    MIDIObjectSetIntegerProperty(dest, kMIDIPropertyUniqueID, 0x4D585032);
    int e = pilot_start(kPort, self.key.UTF8String);
    if (e != 0) {
        [self fail:[NSString stringWithFormat:@"Port %d jest zajęty. Czy Pilot już działa? (%s)", kPort, strerror(e)]];
        return;
    }
    self.activity = [NSProcessInfo.processInfo
            beginActivityWithOptions:NSActivityUserInitiatedAllowingIdleSystemSleep
                              reason:@"Pilot dla Mixxx"];
    self.item = [NSStatusBar.systemStatusBar statusItemWithLength:NSVariableStatusItemLength];
    self.item.button.title = @"Pilot";
    self.item.menu = [NSMenu new];
    self.item.menu.delegate = self;
}
- (void)menuNeedsUpdate:(NSMenu*)m {
    [m removeAllItems];
    NSArray* ips = addresses();
    if (ips.count == 0) [m addItemWithTitle:@"Brak sieci" action:nil keyEquivalent:@""];
    for (NSString* ip in ips) {
        [m addItemWithTitle:[NSString stringWithFormat:@"Na telefonie otwórz: http://%@:%d", ip, kPort]
                     action:nil keyEquivalent:@""];
    }
    [m addItemWithTitle:[@"Kod: " stringByAppendingString:self.key] action:nil keyEquivalent:@""];
    [m addItem:NSMenuItem.separatorItem];
    [[m addItemWithTitle:@"Uruchom Mixxx" action:@selector(mixxx:) keyEquivalent:@""] setTarget:self];
    [m addItemWithTitle:@"Zakończ Pilota" action:@selector(terminate:) keyEquivalent:@"q"];
}
- (void)mixxx:(id)sender {
    [NSWorkspace.sharedWorkspace openURL:[NSURL fileURLWithPath:@"/Applications/Mixxx.app"]];
}
@end

int main(void) {
    @autoreleasepool {
        NSApplication* app = NSApplication.sharedApplication;
        app.activationPolicy = NSApplicationActivationPolicyAccessory;
        static Pilot* p;
        p = [Pilot new];
        app.delegate = p;
        [app run];
    }
    return 0;
}
