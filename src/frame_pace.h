// Phase 2: when to show the real picture after the one between: half a frame later, so that all pictures are evenly apart.
#pragma once
struct FramePace {
    double last = 0, period = 0;   // ms
    // The between picture is on its way to the screen now; returns the time for the real one.
    double RealAt(double now) {
        const double gap = now - last;
        last = now;
        if (gap <= 0 || gap > 100) period = 0;          // the first, or after a pause: nothing to go by
        else period = period > 0 ? period + (gap - period) * 0.15 : gap;
        return now + period / 2;
    }
};
