import sdk, { EventListenerRegister, FFmpegInput, Intercom, MediaObject, MixinProvider, ScryptedDeviceBase, ScryptedDeviceType, ScryptedInterface, ScryptedMimeTypes, Setting, SettingValue, WritableDeviceState } from '@scrypted/sdk';
import { SettingsMixinDeviceBase, SettingsMixinDeviceOptions } from '@scrypted/sdk/settings-mixin';
import { StorageSettings } from '@scrypted/sdk/storage-settings';
import { RingGuard } from './ring-guard';
import { TalkSession } from './wibox-sip';

const { mediaManager, systemManager } = sdk;

class WiboxIntercomMixin extends SettingsMixinDeviceBase<any> implements Intercom {
    storageSettings = new StorageSettings(this, {
        host: {
            title: 'WiBox Host',
            description: 'IP or hostname of the WiBox (required).',
            type: 'string',
            placeholder: '192.168.1.50',
        },
        sipPort: {
            title: 'WiBox SIP Port',
            type: 'number',
            defaultValue: 5060,
        },
        localSipPort: {
            title: 'Local SIP Port',
            description: '0 = automatic (ephemeral).',
            type: 'number',
            defaultValue: 0,
        },
        localIp: {
            title: 'Local IP Override',
            description: 'IP advertised in SIP/SDP. Leave empty to use the interface that routes to the WiBox.',
            type: 'string',
        },
        maxDuration: {
            title: 'Max Talk Duration (seconds)',
            description: 'Hang up automatically after this long.',
            type: 'number',
            defaultValue: 120,
        },
        micGain: {
            title: 'Mic Gain (dB)',
            type: 'number',
            defaultValue: 0,
        },
        requireRing: {
            title: 'Allow talk only after a ring',
            description: 'Answering opens the shared building line (START_CALL). Refuse talkback unless this doorbell rang recently.',
            type: 'boolean',
            defaultValue: true,
        },
        ringWindow: {
            title: 'Ring Window (seconds)',
            description: 'How long after a ring talkback is allowed.',
            type: 'number',
            defaultValue: 90,
        },
        doorLock: {
            title: 'Door Lock Device',
            description: 'Lock that opens this door. When it reports Unlocked during a talk session, hang up after the delay below. Turn the WiBox "Call Hang Up on Door Unlock" setting OFF when using this.',
            type: 'device',
            deviceFilter: `interfaces.includes('${ScryptedInterface.Lock}')`,
        },
        unlockHangupDelay: {
            title: 'Hang Up After Door Unlock (seconds)',
            description: 'Keep the call (video/audio) for this long after the door opens, then hang up and free the building line. 0 = immediately.',
            type: 'number',
            defaultValue: 5,
        },
    });
    lockListener: EventListenerRegister;
    unlockTimer: NodeJS.Timeout;

    ringGuard = new RingGuard();
    ringListener: EventListenerRegister;
    session: TalkSession;
    private remoteHangupAt = 0;
    private startChain: Promise<void> = Promise.resolve();

    constructor(options: SettingsMixinDeviceOptions<any>) {
        super(options);
        if ((options.mixinDeviceState as any)?.binaryState === true)
            this.ringGuard.noteRing();
        this.register();
    }

    /** (Re-)register the doorbell listener. Called from the constructor and on every settings change. */
    register() {
        this.ringListener?.removeListener();
        this.ringListener = systemManager.listenDevice(this.id, ScryptedInterface.BinarySensor, (_source, _details, data) => {
            if (data === true) {
                this.ringGuard.noteRing();
                this.console.log('doorbell ring seen; talkback allowed for', this.storageSettings.values.ringWindow, 'seconds');
            }
        });

        this.lockListener?.removeListener();
        this.lockListener = undefined;
        const lock = this.storageSettings.values.doorLock as { id: string, name: string } | undefined;
        if (lock?.id) {
            this.lockListener = systemManager.listenDevice(lock.id, ScryptedInterface.Lock, (_source, _details, data) => {
                if (data === 'Unlocked')
                    this.onDoorUnlocked();
            });
        }
    }

    private onDoorUnlocked() {
        if (!this.session || this.unlockTimer)
            return;
        const delay = Math.max(0, Number(this.storageSettings.values.unlockHangupDelay) || 0);
        this.console.log(`door unlocked during talk session; hanging up in ${delay}s`);
        // The ring is used up: HomeKit restarts talkback after we hang up, which must not re-open the line.
        this.ringGuard.consume();
        this.unlockTimer = setTimeout(async () => {
            this.unlockTimer = undefined;
            this.remoteHangupAt = Date.now();
            await this.stopSession('door unlocked');
        }, delay * 1000);
    }

    async getMixinSettings(): Promise<Setting[]> {
        return this.storageSettings.getSettings();
    }

    async putMixinSetting(key: string, value: SettingValue) {
        await this.storageSettings.putSetting(key, value);
        // Settings are read fresh from storage on each call; listeners are re-registered here.
        this.register();
    }

    startIntercom(media: MediaObject): Promise<void> {
        // Serialise start/stop so only one call exists at a time.
        const p = this.startChain.then(() => this.doStartIntercom(media));
        this.startChain = p.catch(() => { });
        return p;
    }

    private async doStartIntercom(media: MediaObject) {
        await this.stopSession('new startIntercom');

        const v = this.storageSettings.values;
        try {
            // Even with the ring guard disabled, never redial right after the WiBox hung up on us.
            if (Date.now() - this.remoteHangupAt < 10000)
                throw new Error('WiBox talkback refused: the WiBox ended the call less than 10 s ago.');
            this.ringGuard.check(!!v.requireRing, Number(v.ringWindow) || 90);
        }
        catch (e) {
            this.console.warn((e as Error).message);
            throw e;
        }

        const host = (v.host || '').trim();
        if (!host)
            throw new Error('WiBox Intercom: "WiBox Host" is not configured.');

        const ffmpegInput = await mediaManager.convertMediaObjectToJSON<FFmpegInput>(media, ScryptedMimeTypes.FFmpegInput);
        const ffmpegPath = await mediaManager.getFFmpegPath();

        const session = new TalkSession({
            host,
            sipPort: Number(v.sipPort) || 5060,
            localSipPort: Number(v.localSipPort) || 0,
            localIp: (v.localIp || '').trim() || undefined,
            console: this.console,
            ffmpegPath,
            inputArguments: ffmpegInput.inputArguments,
            gainDb: Number(v.micGain) || 0,
            maxDurationSeconds: Number(v.maxDuration) || 120,
        });
        this.session = session;
        session.once('stopped', (reason: string) => {
            if (this.session === session) {
                this.session = undefined;
                clearTimeout(this.unlockTimer);
                this.unlockTimer = undefined;
            }
            // TalkSession reports this as "call ended: remote BYE".
            if (typeof reason === 'string' && reason.includes('remote BYE')) {
                // The WiBox hung up (door unlocked / panel ended the call). Do not let HomeKit's
                // automatic talkback restart re-open the building line; require a new ring.
                this.ringGuard.consume();
                this.remoteHangupAt = Date.now();
                this.console.log('WiBox ended the call; talkback disabled until the next ring');
            }
        });
        this.console.log(`talkback starting -> sip:wibox@${host}:${Number(v.sipPort) || 5060}`);
        try {
            await session.start();
        }
        catch (e) {
            this.console.error('talkback failed to start', e);
            await session.stop('start failed');
            throw e;
        }
    }

    private async stopSession(reason: string) {
        const s = this.session;
        this.session = undefined;
        await s?.stop(reason);
    }

    async stopIntercom(): Promise<void> {
        await this.stopSession('stopIntercom');
    }

    async release() {
        this.ringListener?.removeListener();
        this.ringListener = undefined;
        this.lockListener?.removeListener();
        this.lockListener = undefined;
        clearTimeout(this.unlockTimer);
        this.unlockTimer = undefined;
        await this.stopSession('mixin released');
        await super.release();
    }
}

export default class WiboxIntercomProvider extends ScryptedDeviceBase implements MixinProvider {
    async canMixin(type: ScryptedDeviceType, interfaces: string[]): Promise<string[]> {
        if (type !== ScryptedDeviceType.Camera && type !== ScryptedDeviceType.Doorbell)
            return;
        if (!interfaces.includes(ScryptedInterface.VideoCamera))
            return;
        return [
            ScryptedInterface.Intercom,
            ScryptedInterface.Settings,
        ];
    }

    async getMixin(mixinDevice: any, mixinDeviceInterfaces: ScryptedInterface[], mixinDeviceState: WritableDeviceState): Promise<any> {
        return new WiboxIntercomMixin({
            group: 'WiBox Intercom',
            groupKey: 'wibox',
            mixinDevice,
            mixinDeviceInterfaces,
            mixinDeviceState,
            mixinProviderNativeId: this.nativeId,
        });
    }

    async releaseMixin(id: string, mixinDevice: any): Promise<void> {
        await mixinDevice.release();
    }
}
