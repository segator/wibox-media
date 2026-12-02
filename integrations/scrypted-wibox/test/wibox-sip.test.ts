// Local tests: a fake WiBox SIP UA on 127.0.0.1 answering with the firmware's fixed SDP.
import assert from 'node:assert/strict';
import child_process from 'node:child_process';
import dgram from 'node:dgram';
import { after, before, test } from 'node:test';
import { RingGuard } from '../src/ring-guard';
import { header, parseSipMessage, SipMessage, TalkSession, WiboxCall } from '../src/wibox-sip';

const LOOPBACK = '127.0.0.1';
const quiet = { log() { }, warn() { }, error() { } };
const logger = process.env.VERBOSE ? console : quiet;

// Copied from wibox-media/src/sip_media/sip_sdp.c sip_sdp_build() (audio 8000, video 8002/96).
function wiboxSdp(ip: string, audioPort: number) {
    return 'v=0\r\n'
        + `o=wibox 123456 654321 IN IP4 ${ip}\r\n`
        + 's=Wibox Media Session\r\n'
        + `c=IN IP4 ${ip}\r\n`
        + 't=0 0\r\n'
        + `m=audio ${audioPort} RTP/AVP 8 101\r\n`
        + 'a=rtpmap:8 PCMA/8000\r\n'
        + 'a=rtpmap:101 telephone-event/8000\r\n'
        + 'a=fmtp:101 0-16\r\n'
        + 'a=sendrecv\r\n'
        + 'm=video 8002 RTP/AVP 96\r\n'
        + 'a=rtpmap:96 H264/90000\r\n'
        + 'a=fmtp:96 packetization-mode=1;profile-level-id=42e01f\r\n'
        + 'a=sendonly\r\n';
}

interface RtpSeen { pt: number; len: number; from: string; seq: number; ts: number; marker: boolean }

class FakeWibox {
    sip: dgram.Socket;
    rtp: dgram.Socket;
    requests: SipMessage[] = [];
    rtpPackets: RtpSeen[] = [];
    inviteSource: dgram.RemoteInfo;
    offerRtpPort: number;
    lastInvite: SipMessage;
    sendProvisional = true;

    async start() {
        this.rtp = await bind();
        this.sip = await bind();
        this.rtp.on('message', (m, r) => {
            this.rtpPackets.push({ pt: m[1] & 0x7f, marker: !!(m[1] & 0x80), len: m.length, from: `${r.address}:${r.port}`, seq: m.readUInt16BE(2), ts: m.readUInt32BE(4) });
            // echo some audio back, as the panel would
            this.rtp.send(m, r.port, r.address);
        });
        this.sip.on('message', (buf, rinfo) => this.onSip(buf, rinfo));
    }

    get sipPort() { return this.sip.address().port; }

    private reply(msg: SipMessage, rinfo: dgram.RemoteInfo, status: number, reason: string, toTag?: string, body = '') {
        const lines = [`SIP/2.0 ${status} ${reason}`];
        for (const v of msg.headers.get('via')) lines.push(`Via: ${v}`);
        lines.push(`From: ${header(msg, 'from')}`,
            `To: ${header(msg, 'to')}${toTag ? `;tag=${toTag}` : ''}`,
            `Call-ID: ${header(msg, 'call-id')}`,
            `CSeq: ${header(msg, 'cseq')}`);
        if (body) lines.push(`Contact: <sip:wibox@${LOOPBACK}:${this.sipPort}>`, 'Content-Type: application/sdp');
        lines.push(`Content-Length: ${Buffer.byteLength(body)}`, '', body);
        this.sip.send(lines.join('\r\n'), rinfo.port, rinfo.address);
    }

    private onSip(buf: Buffer, rinfo: dgram.RemoteInfo) {
        const msg = parseSipMessage(buf);
        if (msg.isResponse) {
            this.requests.push(msg);
            return;
        }
        this.requests.push(msg);
        if (msg.method === 'INVITE') {
            this.inviteSource = rinfo;
            this.lastInvite = msg;
            this.offerRtpPort = parseInt(/m=audio (\d+)/.exec(msg.body)[1]);
            if (this.sendProvisional) this.reply(msg, rinfo, 100, 'Trying');
            this.reply(msg, rinfo, 200, 'OK', 'wibox-1', wiboxSdp(LOOPBACK, this.rtp.address().port));
        }
        else if (msg.method === 'BYE') {
            this.reply(msg, rinfo, 200, 'OK');
        }
    }

    /** Send a BYE to the caller, like the WiBox would on its side hanging up. */
    sendBye() {
        const inv = this.lastInvite;
        const contact = /<([^>]+)>/.exec(header(inv, 'contact'))[1];
        const m = /@([^:;>]+):(\d+)/.exec(contact);
        const lines = [
            `BYE ${contact} SIP/2.0`,
            `Via: SIP/2.0/UDP ${LOOPBACK}:${this.sipPort};branch=z9hG4bKfake`,
            `From: ${header(inv, 'to')};tag=wibox-1`,
            `To: ${header(inv, 'from')}`,
            `Call-ID: ${header(inv, 'call-id')}`,
            'CSeq: 1 BYE',
            'Content-Length: 0', '', ''];
        this.sip.send(lines.join('\r\n'), parseInt(m[2]), m[1]);
    }

    methods() { return this.requests.filter(r => !r.isResponse).map(r => r.method); }

    close() { this.sip.close(); this.rtp.close(); }
}

function bind(): Promise<dgram.Socket> {
    return new Promise((resolve, reject) => {
        const s = dgram.createSocket('udp4');
        s.once('error', reject);
        s.bind(0, LOOPBACK, () => resolve(s));
    });
}

const sleep = (ms: number) => new Promise(r => setTimeout(r, ms));
async function waitFor(cond: () => boolean, ms = 3000) {
    const start = Date.now();
    while (!cond()) {
        if (Date.now() - start > ms) throw new Error('timeout waiting for condition');
        await sleep(10);
    }
}

let wibox: FakeWibox;
before(async () => { wibox = new FakeWibox(); await wibox.start(); });
after(() => wibox.close());

function callOptions() {
    return { host: LOOPBACK, sipPort: wibox.sipPort, localIp: LOOPBACK, bindAddress: LOOPBACK, console: logger };
}

test('INVITE offers PCMA/8 + telephone-event/101 sendrecv; ACK; RTP PT 8 symmetric; BYE', async () => {
    wibox.requests = [];
    wibox.rtpPackets = [];
    const call = new WiboxCall(callOptions());
    const audio = await call.start();
    assert.equal(audio.port, wibox.rtp.address().port);
    assert.equal(audio.address, LOOPBACK);

    const invite = wibox.lastInvite;
    assert.equal(invite.uri, `sip:wibox@${LOOPBACK}:${wibox.sipPort}`);
    assert.match(invite.body, /^m=audio \d+ RTP\/AVP 8 101\r$/m);
    assert.match(invite.body, /a=rtpmap:8 PCMA\/8000/);
    assert.match(invite.body, /a=rtpmap:101 telephone-event\/8000/);
    assert.match(invite.body, /a=sendrecv/);
    assert.match(invite.body, new RegExp(`c=IN IP4 ${LOOPBACK.replace(/\./g, '\\.')}`));
    assert.doesNotMatch(invite.body, /m=video/);

    await waitFor(() => wibox.methods().includes('ACK'));
    const ack = wibox.requests.find(r => r.method === 'ACK');
    assert.equal(header(ack, 'call-id'), header(invite, 'call-id'));
    assert.match(header(ack, 'to'), /tag=wibox-1/);

    for (let i = 0; i < 5; i++) {
        const p = Buffer.alloc(172);
        p[0] = 0x80; p[1] = 8;
        call.sendRtp(p);
    }
    await waitFor(() => wibox.rtpPackets.length >= 5);
    assert.equal(wibox.rtpPackets[0].from, `${LOOPBACK}:${wibox.offerRtpPort}`, 'RTP must come from the advertised port');
    await waitFor(() => call.rtpPacketsReceived > 0);

    await call.hangup();
    assert.ok(wibox.methods().includes('BYE'));
    assert.equal(call.state, 'ended');
    assert.equal(call.sipSocket, undefined);
});

test('remote BYE ends the call and is answered 200 OK', async () => {
    wibox.requests = [];
    const call = new WiboxCall(callOptions());
    await call.start();
    const ended = new Promise(r => call.once('ended', r));
    wibox.sendBye();
    assert.equal(await ended, 'remote BYE');
    await waitFor(() => wibox.requests.some(r => r.isResponse && r.status === 200 && /BYE/.test(header(r, 'cseq'))));
    assert.ok(!wibox.methods().includes('BYE'), 'must not send our own BYE after remote BYE');
});

test('INVITE timeout when nobody answers', async () => {
    const silent = await bind();
    const call = new WiboxCall({ ...callOptions(), sipPort: silent.address().port, inviteTimeoutMs: 600 });
    await assert.rejects(call.start(), /did not answer INVITE/);
    assert.equal(call.state, 'ended');
    silent.close();
});

const ffmpegAvailable = child_process.spawnSync('ffmpeg', ['-version']).status === 0;

test('TalkSession: ffmpeg encodes pcm_alaw 8 kHz into 20 ms PT 8 RTP packets', { skip: !ffmpegAvailable && 'ffmpeg not in PATH' }, async () => {
    wibox.requests = [];
    wibox.rtpPackets = [];
    const session = new TalkSession({
        ...callOptions(),
        ffmpegPath: 'ffmpeg',
        // 1 s of a 44.1 kHz stereo tone, read in real time, like a live talkback input.
        inputArguments: ['-re', '-f', 'lavfi', '-i', 'sine=frequency=440:sample_rate=44100:duration=1', '-ac', '2'],
        gainDb: -3,
        maxDurationSeconds: 10,
    });
    const stopped = new Promise(r => session.once('stopped', r));
    await session.start();
    assert.match(await stopped as string, /ffmpeg exited/);
    assert.ok(wibox.rtpPackets.length >= 45, `expected ~50 packets, got ${wibox.rtpPackets.length}`);
    for (const p of wibox.rtpPackets) {
        assert.equal(p.pt, 8);
        assert.equal(p.len, 12 + 160);
        assert.equal(p.from, `${LOOPBACK}:${wibox.offerRtpPort}`);
    }
    assert.ok(wibox.rtpPackets[0].marker);
    for (let i = 1; i < wibox.rtpPackets.length; i++) {
        assert.equal(wibox.rtpPackets[i].seq, (wibox.rtpPackets[i - 1].seq + 1) & 0xffff);
        assert.equal(wibox.rtpPackets[i].ts, (wibox.rtpPackets[i - 1].ts + 160) >>> 0);
    }
    assert.deepEqual(wibox.methods(), ['INVITE', 'ACK', 'BYE']);
});

test('TalkSession: max duration hangs up', { skip: !ffmpegAvailable && 'ffmpeg not in PATH' }, async () => {
    wibox.requests = [];
    const session = new TalkSession({
        ...callOptions(),
        ffmpegPath: 'ffmpeg',
        inputArguments: ['-re', '-f', 'lavfi', '-i', 'sine=frequency=440:sample_rate=8000:duration=30'],
        maxDurationSeconds: 1,
    });
    const stopped = new Promise(r => session.once('stopped', r));
    await session.start();
    assert.equal(await stopped, 'max duration');
    assert.ok(wibox.methods().includes('BYE'));
    await waitFor(() => session.ffmpeg.exitCode !== null || session.ffmpeg.signalCode !== null);
});

test('RingGuard.consume requires a new ring after the WiBox hung up', () => {
    const g = new RingGuard();
    g.noteRing(1000);
    assert.doesNotThrow(() => g.check(true, 90, 2000));
    g.consume();
    assert.throws(() => g.check(true, 90, 3000), /no doorbell ring/);
    g.noteRing(4000);
    assert.doesNotThrow(() => g.check(true, 90, 5000));
});

test('RingGuard refuses without a recent ring and allows within the window', () => {
    const g = new RingGuard();
    const now = 1_000_000;
    assert.throws(() => g.check(true, 90, now), /no doorbell ring/);
    g.check(false, 90, now); // disabled: always allowed
    g.noteRing(now);
    g.check(true, 90, now + 30_000);
    g.check(true, 90, now + 90_000);
    assert.throws(() => g.check(true, 90, now + 91_000), /outside the 90s ring window/);
    g.check(false, 90, now + 500_000);
});
