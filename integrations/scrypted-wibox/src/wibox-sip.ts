// Minimal SIP UAC + PCMA RTP sender for the Fermax WiBox (wibox-media firmware).
// Pure Node (no Scrypted imports) so it can be tested locally against a fake UA.
//
// Firmware facts this relies on (wibox-media/src/sip_media/):
// - UDP 5060, no auth, auto-answers INVITE with 200 OK (sip_calling.c).
// - Fixed answer SDP: m=audio <port> RTP/AVP 8 101 (+ optional m=video) (sip_sdp.c).
// - It sends its RTP to the INVITE's source IP and our SDP audio port, and plays every
//   non-DTMF RTP payload it receives on its audio port as PCMA. Its receive buffer is
//   audio_buffer_size(160)+12 bytes, so packets must carry exactly 20 ms (160 bytes).
// - ACK/BYE are matched by Call-ID only.

import child_process from 'child_process';
import crypto from 'crypto';
import dgram from 'dgram';
import { EventEmitter } from 'events';

export interface Logger {
    log(...args: any[]): void;
    warn(...args: any[]): void;
    error(...args: any[]): void;
}

export const PCMA_PT = 8;
export const DTMF_PT = 101;
export const SAMPLES_PER_PACKET = 160; // 20 ms @ 8 kHz, 1 byte/sample A-law
export const INVITE_TIMEOUT_MS = 5000;

const rand = (bytes = 8) => crypto.randomBytes(bytes).toString('hex');

export interface SipMessage {
    isResponse: boolean;
    method?: string;
    uri?: string;
    status?: number;
    reason?: string;
    headers: Map<string, string[]>;
    body: string;
}

const COMPACT: Record<string, string> = { v: 'via', f: 'from', t: 'to', i: 'call-id', m: 'contact', l: 'content-length', c: 'content-type' };

export function parseSipMessage(buf: Buffer | string): SipMessage {
    const text = buf.toString();
    const split = text.indexOf('\r\n\r\n');
    const head = split >= 0 ? text.substring(0, split) : text;
    const body = split >= 0 ? text.substring(split + 4) : '';
    const lines = head.split(/\r?\n/);
    const first = lines.shift() || '';
    const headers = new Map<string, string[]>();
    for (const line of lines) {
        const idx = line.indexOf(':');
        if (idx < 0)
            continue;
        let name = line.substring(0, idx).trim().toLowerCase();
        name = COMPACT[name] || name;
        const value = line.substring(idx + 1).trim();
        if (!headers.has(name))
            headers.set(name, []);
        headers.get(name).push(value);
    }
    const m = /^SIP\/2\.0\s+(\d{3})\s*(.*)$/.exec(first);
    if (m)
        return { isResponse: true, status: parseInt(m[1]), reason: m[2], headers, body };
    const r = /^(\w+)\s+(\S+)\s+SIP\/2\.0$/.exec(first);
    return { isResponse: false, method: r?.[1], uri: r?.[2], headers, body };
}

export function header(msg: SipMessage, name: string): string | undefined {
    return msg.headers.get(name.toLowerCase())?.[0];
}

export function tagOf(value: string | undefined): string | undefined {
    return /;\s*tag=([^;>\s]+)/i.exec(value || '')?.[1];
}

export function uriOf(value: string | undefined): string | undefined {
    if (!value)
        return;
    const angle = /<([^>]+)>/.exec(value);
    if (angle)
        return angle[1];
    return value.split(';')[0].trim();
}

export interface SdpAudio {
    address: string;
    port: number;
    payloadTypes: number[];
}

export function parseSdpAudio(sdp: string, fallbackAddress: string): SdpAudio | undefined {
    let sessionAddress = fallbackAddress;
    let mediaAddress: string;
    let audio: { port: number; payloadTypes: number[] };
    let inAudio = false;
    for (const raw of sdp.split(/\r?\n/)) {
        const line = raw.trim();
        if (line.startsWith('m=')) {
            inAudio = line.startsWith('m=audio ');
            if (inAudio && !audio) {
                const parts = line.substring(2).split(/\s+/);
                audio = { port: parseInt(parts[1]), payloadTypes: parts.slice(3).map(p => parseInt(p)) };
            }
            continue;
        }
        const c = /^c=IN IP4 (\S+)/.exec(line);
        if (c) {
            if (!audio)
                sessionAddress = c[1];
            else if (inAudio)
                mediaAddress = c[1];
        }
    }
    if (!audio || !audio.port)
        return;
    let address = mediaAddress || sessionAddress;
    if (!address || address === '0.0.0.0')
        address = fallbackAddress;
    return { address, port: audio.port, payloadTypes: audio.payloadTypes };
}

export function buildOfferSdp(localIp: string, rtpPort: number, sessionId: number): string {
    return [
        'v=0',
        `o=scrypted ${sessionId} ${sessionId} IN IP4 ${localIp}`,
        's=Scrypted WiBox Talkback',
        `c=IN IP4 ${localIp}`,
        't=0 0',
        `m=audio ${rtpPort} RTP/AVP ${PCMA_PT} ${DTMF_PT}`,
        `a=rtpmap:${PCMA_PT} PCMA/8000`,
        `a=rtpmap:${DTMF_PT} telephone-event/8000`,
        `a=fmtp:${DTMF_PT} 0-16`,
        'a=ptime:20',
        'a=sendrecv',
        '',
    ].join('\r\n');
}

/** Find the local IP the kernel would use to reach host (no packets are sent). */
export async function detectLocalIp(host: string, port: number): Promise<string> {
    const s = dgram.createSocket('udp4');
    try {
        await new Promise<void>((resolve, reject) => {
            s.once('error', reject);
            s.connect(port, host, () => resolve());
        });
        return s.address().address;
    }
    finally {
        s.close();
    }
}

function bindUdp(port: number, address: string): Promise<dgram.Socket> {
    return new Promise((resolve, reject) => {
        const s = dgram.createSocket('udp4');
        s.once('error', reject);
        s.bind(port, address, () => {
            s.removeListener('error', reject);
            resolve(s);
        });
    });
}

/** Packetises a raw A-law byte stream into 20 ms RTP packets (PT 8). */
export class PcmaRtpPacketizer {
    private pending: Buffer = Buffer.alloc(0);
    seq = crypto.randomBytes(2).readUInt16BE(0);
    timestamp = crypto.randomBytes(4).readUInt32BE(0);
    ssrc = crypto.randomBytes(4).readUInt32BE(0);
    packets = 0;
    private first = true;

    constructor(private send: (packet: Buffer) => void) {
    }

    push(data: Buffer) {
        this.pending = this.pending.length ? Buffer.concat([this.pending, data]) : data;
        while (this.pending.length >= SAMPLES_PER_PACKET) {
            const payload = this.pending.subarray(0, SAMPLES_PER_PACKET);
            this.pending = this.pending.subarray(SAMPLES_PER_PACKET);
            const h = Buffer.alloc(12);
            h[0] = 0x80;
            h[1] = (this.first ? 0x80 : 0) | PCMA_PT;
            h.writeUInt16BE(this.seq, 2);
            h.writeUInt32BE(this.timestamp, 4);
            h.writeUInt32BE(this.ssrc, 8);
            this.first = false;
            this.seq = (this.seq + 1) & 0xffff;
            this.timestamp = (this.timestamp + SAMPLES_PER_PACKET) >>> 0;
            this.packets++;
            this.send(Buffer.concat([h, payload]));
        }
    }
}

export interface WiboxCallOptions {
    host: string;
    sipPort?: number;
    /** 0 = ephemeral. */
    localSipPort?: number;
    /** IP advertised in Via/Contact/SDP. Empty = auto-detect. */
    localIp?: string;
    /** Address our SIP/RTP sockets bind to. Default 0.0.0.0. */
    bindAddress?: string;
    inviteTimeoutMs?: number;
    console: Logger;
}

type CallState = 'idle' | 'inviting' | 'established' | 'ended';

/**
 * One outgoing call to the WiBox. Emits 'ended' (reason: string) exactly once.
 * The RTP socket is bound before the INVITE and is used both to send (symmetric RTP)
 * and to drain whatever the WiBox sends back.
 */
export class WiboxCall extends EventEmitter {
    state: CallState = 'idle';
    localIp: string;
    sipSocket: dgram.Socket;
    rtpSocket: dgram.Socket;
    remoteAudio: SdpAudio;
    rtpPacketsReceived = 0;
    private callId = `${rand(12)}@scrypted-wibox`;
    private fromTag = rand(6);
    private toTag: string;
    private remoteTarget: string;
    private cseq = 1;
    private inviteBranch = `z9hG4bK${rand(8)}`;
    private lastInvite: string;
    private ackMessage: string;
    private pendingBye: { resolve: () => void };
    private sipPort: number;

    constructor(public options: WiboxCallOptions) {
        super();
        this.sipPort = options.sipPort || 5060;
        this.remoteTarget = `sip:wibox@${options.host}:${this.sipPort}`;
    }

    private get c() {
        return this.options.console;
    }

    private sendSip(text: string) {
        this.sipSocket?.send(text, this.sipPort, this.options.host);
    }

    private localSipPort() {
        return this.sipSocket.address().port;
    }

    private via(branch: string) {
        return `SIP/2.0/UDP ${this.localIp}:${this.localSipPort()};branch=${branch};rport`;
    }

    private buildRequest(method: string, uri: string, cseq: number, branch: string, extra: string[] = [], body = '', contentType?: string) {
        const lines = [
            `${method} ${uri} SIP/2.0`,
            `Via: ${this.via(branch)}`,
            'Max-Forwards: 70',
            `From: "Scrypted" <sip:scrypted@${this.localIp}>;tag=${this.fromTag}`,
            `To: <sip:wibox@${this.options.host}>${this.toTag ? `;tag=${this.toTag}` : ''}`,
            `Call-ID: ${this.callId}`,
            `CSeq: ${cseq} ${method}`,
            `Contact: <sip:scrypted@${this.localIp}:${this.localSipPort()}>`,
            'User-Agent: scrypted-wibox-intercom',
            ...extra,
        ];
        if (contentType)
            lines.push(`Content-Type: ${contentType}`);
        lines.push(`Content-Length: ${Buffer.byteLength(body)}`, '', body);
        return lines.join('\r\n');
    }

    /** Bind sockets, INVITE, wait for 200 OK, ACK. Resolves once established. */
    async start(): Promise<SdpAudio> {
        if (this.state !== 'idle')
            throw new Error(`call already ${this.state}`);
        this.state = 'inviting';
        const { host } = this.options;
        const bindAddress = this.options.bindAddress || '0.0.0.0';
        try {
            this.localIp = this.options.localIp || await detectLocalIp(host, this.sipPort);
            this.rtpSocket = await bindUdp(0, bindAddress);
            this.sipSocket = await bindUdp(this.options.localSipPort || 0, bindAddress);
        }
        catch (e) {
            this.cleanup();
            this.state = 'ended';
            throw e;
        }
        this.rtpSocket.on('message', () => {
            if (this.rtpPacketsReceived++ === 0)
                this.c.log('RTP: first packet received from WiBox (drained; panel audio comes via RTSP)');
        });
        this.rtpSocket.on('error', e => this.c.error('RTP socket error', e));
        this.sipSocket.on('error', e => {
            this.c.error('SIP socket error', e);
            this.end('sip socket error');
        });

        const rtpPort = this.rtpSocket.address().port;
        this.c.log(`SIP: local ${this.localIp}:${this.localSipPort()} (bind ${bindAddress}), RTP port ${rtpPort}`);
        const sdp = buildOfferSdp(this.localIp, rtpPort, Date.now() % 1e9);
        this.lastInvite = this.buildRequest('INVITE', this.remoteTarget, this.cseq, this.inviteBranch, [
            'Allow: INVITE, ACK, BYE, CANCEL, OPTIONS',
        ], sdp, 'application/sdp');

        const result = new Promise<SdpAudio>((resolve, reject) => {
            let provisional = false;
            let retransmit: NodeJS.Timeout;
            let interval = 500;
            const finish = (err?: Error, audio?: SdpAudio) => {
                clearTimeout(timeout);
                clearTimeout(retransmit);
                this.removeListener('_invite_response', onResponse);
                err ? reject(err) : resolve(audio);
            };
            const timeout = setTimeout(() => {
                if (provisional) {
                    this.c.warn('SIP: no final response, sending CANCEL');
                    this.sendSip(this.buildRequest('CANCEL', this.remoteTarget, this.cseq, this.inviteBranch));
                }
                finish(new Error(`WiBox did not answer INVITE within ${this.options.inviteTimeoutMs || INVITE_TIMEOUT_MS} ms`));
            }, this.options.inviteTimeoutMs || INVITE_TIMEOUT_MS);
            const resend = () => {
                retransmit = setTimeout(() => {
                    if (provisional)
                        return;
                    this.c.log('SIP: retransmitting INVITE');
                    this.sendSip(this.lastInvite);
                    interval = Math.min(interval * 2, 4000);
                    resend();
                }, interval);
            };
            const onResponse = (msg: SipMessage, from: dgram.RemoteInfo) => {
                const status = msg.status;
                if (status < 200) {
                    provisional = true;
                    this.c.log(`SIP: <- ${status} ${msg.reason}`);
                    return;
                }
                if (status < 300) {
                    this.c.log(`SIP: <- ${status} ${msg.reason} from ${from.address}:${from.port}`);
                    this.toTag = tagOf(header(msg, 'to'));
                    const contact = uriOf(header(msg, 'contact'));
                    if (contact)
                        this.remoteTarget = contact;
                    this.sendAck();
                    const audio = parseSdpAudio(msg.body, host);
                    if (!audio) {
                        finish(new Error('200 OK without audio SDP'));
                        return;
                    }
                    if (!audio.payloadTypes.includes(PCMA_PT))
                        this.c.warn(`SIP: answer audio payloads ${audio.payloadTypes.join(',')} do not include PCMA(8); sending PCMA anyway`);
                    finish(undefined, audio);
                    return;
                }
                this.c.error(`SIP: <- ${status} ${msg.reason}`);
                // ACK for non-2xx final response reuses the INVITE branch.
                const ack = [
                    `ACK ${this.remoteTarget} SIP/2.0`,
                    `Via: ${this.via(this.inviteBranch)}`,
                    'Max-Forwards: 70',
                    `From: "Scrypted" <sip:scrypted@${this.localIp}>;tag=${this.fromTag}`,
                    `To: ${header(msg, 'to')}`,
                    `Call-ID: ${this.callId}`,
                    `CSeq: ${this.cseq} ACK`,
                    'Content-Length: 0', '', '',
                ].join('\r\n');
                this.sendSip(ack);
                finish(new Error(`WiBox rejected INVITE: ${status} ${msg.reason}`));
            };
            this.on('_invite_response', onResponse);
            this.c.log(`SIP: -> INVITE ${this.remoteTarget} (Call-ID ${this.callId})`);
            this.sendSip(this.lastInvite);
            resend();
        });

        this.sipSocket.on('message', (buf, rinfo) => this.onSipMessage(buf, rinfo));

        try {
            this.remoteAudio = await result;
        }
        catch (e) {
            this.end(`invite failed: ${(e as Error).message}`);
            throw e;
        }
        if (this.state !== 'inviting')
            throw new Error(`call ${this.state} during setup`);
        this.state = 'established';
        this.c.log(`SIP: call established, WiBox audio RTP ${this.remoteAudio.address}:${this.remoteAudio.port}`);
        return this.remoteAudio;
    }

    private sendAck() {
        if (!this.ackMessage) {
            this.ackMessage = this.buildRequest('ACK', this.remoteTarget, this.cseq, `z9hG4bK${rand(8)}`);
        }
        this.c.log('SIP: -> ACK');
        this.sendSip(this.ackMessage);
    }

    private onSipMessage(buf: Buffer, rinfo: dgram.RemoteInfo) {
        let msg: SipMessage;
        try {
            msg = parseSipMessage(buf);
        }
        catch (e) {
            return;
        }
        if (msg.isResponse) {
            const cseq = header(msg, 'cseq') || '';
            if (header(msg, 'call-id') !== this.callId)
                return;
            if (/INVITE$/i.test(cseq)) {
                if (this.state === 'inviting')
                    this.emit('_invite_response', msg, rinfo);
                else if (msg.status >= 200 && msg.status < 300 && this.ackMessage) {
                    this.c.log('SIP: <- retransmitted 200 OK');
                    this.sendAck();
                }
            }
            else if (/BYE$/i.test(cseq)) {
                this.c.log(`SIP: <- ${msg.status} ${msg.reason} (BYE)`);
                this.pendingBye?.resolve();
            }
            return;
        }

        const respond = (status: number, reason: string, sent?: () => void) => {
            const lines = [`SIP/2.0 ${status} ${reason}`];
            for (const via of msg.headers.get('via') || [])
                lines.push(`Via: ${via}`);
            lines.push(
                `From: ${header(msg, 'from')}`,
                `To: ${header(msg, 'to')}`,
                `Call-ID: ${header(msg, 'call-id')}`,
                `CSeq: ${header(msg, 'cseq')}`,
                'Content-Length: 0', '', '');
            this.sipSocket.send(lines.join('\r\n'), rinfo.port, rinfo.address, () => sent?.());
        };

        this.c.log(`SIP: <- ${msg.method} from ${rinfo.address}:${rinfo.port}`);
        if (msg.method === 'BYE') {
            if (header(msg, 'call-id') !== this.callId) {
                respond(481, 'Call/Transaction Does Not Exist');
                return;
            }
            // close the socket only after the 200 OK has left
            respond(200, 'OK', () => this.end('remote BYE', false));
        }
        else if (msg.method === 'OPTIONS') {
            respond(200, 'OK');
        }
        else if (msg.method === 'ACK') {
            // nothing
        }
        else {
            respond(405, 'Method Not Allowed');
        }
    }

    /** Send RTP from the advertised RTP port (symmetric). */
    sendRtp(packet: Buffer) {
        if (this.state !== 'established' || !this.remoteAudio)
            return;
        this.rtpSocket.send(packet, this.remoteAudio.port, this.remoteAudio.address);
    }

    /** Hang up (BYE if established) and release sockets. Idempotent. */
    async hangup(reason = 'local hangup') {
        await this.end(reason, true);
    }

    private async end(reason: string, sendBye = true) {
        if (this.state === 'ended')
            return;
        const wasEstablished = this.state === 'established';
        this.state = 'ended';
        if (sendBye && wasEstablished && this.sipSocket) {
            this.cseq++;
            const bye = this.buildRequest('BYE', this.remoteTarget, this.cseq, `z9hG4bK${rand(8)}`);
            this.c.log(`SIP: -> BYE (${reason})`);
            await new Promise<void>(resolve => {
                let tries = 0;
                let timer: NodeJS.Timeout;
                const done = () => {
                    clearTimeout(timer);
                    this.pendingBye = undefined;
                    resolve();
                };
                this.pendingBye = { resolve: done };
                const send = () => {
                    if (tries++ >= 4) {
                        this.c.warn('SIP: no response to BYE');
                        done();
                        return;
                    }
                    this.sendSip(bye);
                    timer = setTimeout(send, 500);
                };
                send();
            });
        }
        else {
            this.c.log(`SIP: call ended (${reason})`);
        }
        this.cleanup();
        this.emit('ended', reason);
    }

    private cleanup() {
        for (const s of [this.sipSocket, this.rtpSocket]) {
            try {
                s?.close();
            }
            catch (e) {
            }
        }
        this.sipSocket = undefined;
        this.rtpSocket = undefined;
    }
}

export interface TalkSessionOptions extends WiboxCallOptions {
    ffmpegPath: string;
    /** FFmpegInput.inputArguments (must include -i). */
    inputArguments: string[];
    gainDb?: number;
    maxDurationSeconds?: number;
}

/** WiboxCall + ffmpeg (any input -> raw A-law 8 kHz mono on stdout) + RTP packetizer. */
export class TalkSession extends EventEmitter {
    call: WiboxCall;
    ffmpeg: child_process.ChildProcess;
    packetizer: PcmaRtpPacketizer;
    private maxTimer: NodeJS.Timeout;
    private stopped = false;

    constructor(public options: TalkSessionOptions) {
        super();
        this.call = new WiboxCall(options);
    }

    static buildFfmpegArgs(inputArguments: string[], gainDb = 0) {
        const filters = [];
        if (gainDb)
            filters.push(`volume=${gainDb}dB`);
        filters.push('aresample=8000', 'aformat=sample_fmts=s16:channel_layouts=mono');
        return [
            '-hide_banner', '-nostats', '-loglevel', 'warning',
            ...inputArguments,
            '-vn', '-sn', '-dn',
            '-af', filters.join(','),
            '-acodec', 'pcm_alaw', '-ar', '8000', '-ac', '1',
            '-flush_packets', '1',
            '-f', 'alaw', 'pipe:1',
        ];
    }

    async start() {
        const c = this.options.console;
        this.call.once('ended', reason => this.stop(`call ended: ${reason}`));
        await this.call.start();
        if (this.stopped)
            throw new Error('talk session stopped during call setup');

        this.packetizer = new PcmaRtpPacketizer(p => this.call.sendRtp(p));
        const args = TalkSession.buildFfmpegArgs(this.options.inputArguments, this.options.gainDb);
        c.log(`ffmpeg: ${this.options.ffmpegPath} ${args.join(' ')}`);
        const cp = child_process.spawn(this.options.ffmpegPath, args, { stdio: ['ignore', 'pipe', 'pipe'] });
        this.ffmpeg = cp;
        let firstData = true;
        cp.stdout.on('data', (d: Buffer) => {
            if (firstData) {
                firstData = false;
                c.log('ffmpeg: audio flowing, sending PCMA RTP');
            }
            this.packetizer.push(d);
        });
        cp.stderr.on('data', (d: Buffer) => c.log(`ffmpeg: ${d.toString().trim()}`));
        cp.on('error', e => {
            c.error('ffmpeg failed to start', e);
            this.stop('ffmpeg error');
        });
        cp.on('exit', (code, signal) => {
            c.log(`ffmpeg exited code=${code} signal=${signal}`);
            this.stop('ffmpeg exited');
        });

        const max = this.options.maxDurationSeconds;
        if (max > 0) {
            this.maxTimer = setTimeout(() => {
                c.log(`max talk duration ${max}s reached, hanging up`);
                this.stop('max duration');
            }, max * 1000);
        }
    }

    async stop(reason = 'stop') {
        if (this.stopped)
            return;
        this.stopped = true;
        clearTimeout(this.maxTimer);
        const c = this.options.console;
        c.log(`talk session stopping: ${reason} (RTP sent=${this.packetizer?.packets || 0}, received=${this.call.rtpPacketsReceived})`);
        if (this.ffmpeg && this.ffmpeg.exitCode === null && !this.ffmpeg.killed)
            this.ffmpeg.kill('SIGKILL');
        await this.call.hangup(reason);
        this.emit('stopped', reason);
    }
}
