"use strict";
// Volume, mute and microphone from the Mixxx Pilot web page.
// eslint-disable-next-line no-var
var MixxxPilot = {
    // 0.5 is 0 dB on the main gain knob: the phone can never amplify.
    MAX: 0.5,
    STEP_MS: 20,
    muted: false,
    restore: 0,
    target: 0,
    lastSet: -1,
    timer: 0,
};

MixxxPilot.gain = () => engine.getParameter("[Master]", "gain");

MixxxPilot.send = (cc, value) => midi.sendShortMsg(0xB0, cc, value);

MixxxPilot.sendState = () => {
    const level = MixxxPilot.muted ? MixxxPilot.restore : MixxxPilot.target;
    const v = Math.max(0, Math.min(127, Math.round(level / MixxxPilot.MAX * 127)));
    MixxxPilot.send(0x10, v);
    MixxxPilot.send(0x11, MixxxPilot.muted ? 127 : 0);
    MixxxPilot.send(0x12, engine.getValue("[Microphone]", "talkover") > 0 ? 127 : 0);
    MixxxPilot.send(0x13, 127);
};

MixxxPilot.stopRamp = () => {
    if (MixxxPilot.timer) {
        engine.stopTimer(MixxxPilot.timer);
        MixxxPilot.timer = 0;
    }
};

// Moves the volume smoothly, the full range takes about half a second.
MixxxPilot.rampTo = (target) => {
    MixxxPilot.target = target;
    if (MixxxPilot.timer) {
        return;
    }
    MixxxPilot.lastSet = MixxxPilot.gain();
    MixxxPilot.timer = engine.beginTimer(MixxxPilot.STEP_MS, () => {
        if (Math.abs(MixxxPilot.gain() - MixxxPilot.lastSet) >= 0.002) {
            MixxxPilot.gainChanged();
            return;
        }
        const diff = MixxxPilot.target - MixxxPilot.gain();
        const step = Math.max(-0.02, Math.min(0.02, diff));
        const done = Math.abs(diff) <= 0.02;
        const next = done ? MixxxPilot.target : MixxxPilot.gain() + step;
        MixxxPilot.lastSet = next;
        engine.setParameter("[Master]", "gain", next);
        if (done) {
            MixxxPilot.stopRamp();
        }
    });
};

MixxxPilot.volume = (_channel, _control, value) => {
    const level = value / 127 * MixxxPilot.MAX;
    if (MixxxPilot.muted) {
        MixxxPilot.restore = level;
    } else {
        MixxxPilot.rampTo(level);
    }
    MixxxPilot.sendState();
};

MixxxPilot.mute = (_channel, _control, value) => {
    const mute = value > 0;
    if (mute !== MixxxPilot.muted) {
        MixxxPilot.muted = mute;
        if (mute) {
            MixxxPilot.restore = MixxxPilot.target;
            MixxxPilot.rampTo(0);
        } else {
            MixxxPilot.rampTo(MixxxPilot.restore);
        }
    }
    MixxxPilot.sendState();
};

MixxxPilot.mic = (_channel, _control, value) => {
    engine.setValue("[Microphone]", "talkover", value > 0 ? 1 : 0);
    MixxxPilot.sendState();
};

// The volume was changed elsewhere (Hercules or mouse): that always wins.
MixxxPilot.gainChanged = () => {
    const gain = MixxxPilot.gain();
    if (Math.abs(gain - MixxxPilot.lastSet) < 0.002) {
        return;
    }
    MixxxPilot.stopRamp();
    MixxxPilot.muted = false;
    MixxxPilot.lastSet = gain;
    MixxxPilot.target = gain;
    MixxxPilot.sendState();
};

MixxxPilot.init = () => {
    MixxxPilot.target = MixxxPilot.lastSet = MixxxPilot.gain();
    engine.makeConnection("[Master]", "gain", MixxxPilot.gainChanged);
    engine.makeConnection("[Microphone]", "talkover", MixxxPilot.sendState);
    engine.beginTimer(1000, MixxxPilot.sendState);
    MixxxPilot.sendState();
};

MixxxPilot.shutdown = () => {
    MixxxPilot.stopRamp();
};
