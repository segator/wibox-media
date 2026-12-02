/*
 * Interface of the GK710x audio processing library (libap.so).
 *
 * Reconstructed for the WiBox build image from the DWARF type information of
 * the released wibox-media-daemon and the symbols exported by libap.so. The
 * layout must stay identical to the vendor header: 9 x 4-byte fields, 36 bytes.
 */
#ifndef WIBOX_GK710X_AUDIO_PROCESS_H
#define WIBOX_GK710X_AUDIO_PROCESS_H

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    AUDIO_PROCESS_SAMPLE_RATE_8000 = 8000,
    AUDIO_PROCESS_SAMPLE_RATE_16000 = 16000
} AUDIO_PROCESS_SmpleRateEnumT;

typedef enum {
    AUDIO_PROCESS_FALSE = 0,
    AUDIO_PROCESS_TRUE = 1
} AUDIO_PROCESS_BOOL;

typedef enum {
    AUDIO_PROCESS_AEC_DISABLE = 0,
    AUDIO_PROCESS_AEC_FIXED = 1,
    AUDIO_PROCESS_AEC_FLOAT = 2
} AUDIO_PROCESS_AecModeT;

typedef struct {
    AUDIO_PROCESS_SmpleRateEnumT sampleRate; /* offset 0x00 */
    AUDIO_PROCESS_BOOL nsEnable;             /* offset 0x04 */
    AUDIO_PROCESS_BOOL agcEnable;            /* offset 0x08 */
    AUDIO_PROCESS_AecModeT aecMode;          /* offset 0x0c */
    unsigned int nsParam;                    /* offset 0x10 */
    unsigned int aecFixedParam;              /* offset 0x14 */
    unsigned int aecFloatParam;              /* offset 0x18 */
    unsigned int agcParam;                   /* offset 0x1c */
    unsigned int frameSamples;               /* offset 0x20 */
} audio_process_attribute;

typedef char audio_process_attribute_size_check
    [(sizeof(audio_process_attribute) == 36) ? 1 : -1];

int audio_process_init(audio_process_attribute *attr);
int audio_process_proc(void *ai_data, void *ao_data, void *aec_data);
int audio_process_deinit(void);

#ifdef __cplusplus
}
#endif

#endif /* WIBOX_GK710X_AUDIO_PROCESS_H */
