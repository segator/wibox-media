// Answering a SIP call on the WiBox sends START_CALL to the panel MCU, which occupies the
// shared building line. Only allow talkback shortly after this doorbell actually rang.

export class RingGuard {
    lastRingAt = 0;

    noteRing(now = Date.now()) {
        this.lastRingAt = now;
    }

    /**
     * Use up the current ring: the WiBox ended the call itself (e.g. hang-up on door unlock).
     * HomeKit immediately restarts talkback after a remote BYE; without this the line would be
     * re-opened right after the door was opened. A new ring is required to talk again.
     */
    consume() {
        this.lastRingAt = 0;
    }

    /** Throws if talk is not allowed. */
    check(enabled: boolean, windowSeconds: number, now = Date.now()) {
        if (!enabled)
            return;
        if (!this.lastRingAt)
            throw new Error('WiBox talkback refused: no doorbell ring seen yet ("Allow talk only after a ring" is enabled).');
        const age = (now - this.lastRingAt) / 1000;
        if (age > windowSeconds)
            throw new Error(`WiBox talkback refused: last ring was ${Math.round(age)}s ago, outside the ${windowSeconds}s ring window.`);
    }
}
