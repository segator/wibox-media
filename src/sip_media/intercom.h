#ifndef INTERCOM_H
#define INTERCOM_H

/**
 * Intercom device communication module
 * Handles commands to /dev/ttySGK1
 */

// Available intercom commands
typedef enum {
    INTERCOM_CMD_UNLOCK_DOOR,
    INTERCOM_CMD_START_CALL,
    INTERCOM_CMD_STOP_CALL,
    INTERCOM_CMD_ENABLE_PUSH_STATE,
    INTERCOM_CMD_DISABLE_PUSH_STATE,
    /*
     * F1 auxiliary output. In the reference installation it drives the hall
     * camera video switcher (installation-specific). Channel 2 / PANEL2
     * (FB 14 11 30) is deliberately not a TX command: with channel 1 open the
     * MCU answers HANG_UP_1 and the call ends (see docs/codes.md).
     */
    INTERCOM_CMD_F1_ON,
    INTERCOM_CMD_F1_OFF
} intercom_cmd_t;

/**
 * Initialize intercom module
 * @return 0 on success, -1 on failure
 */
int intercom_init(void);

/**
 * Send command to intercom device
 * @param cmd Command to send
 * @return 0 on success, -1 on failure
 */
int intercom_send_command(intercom_cmd_t cmd);

/**
 * Send a raw 3-byte command to the MCU, appending the checksum.
 * Used for the VDS address frames, whose data byte is variable and therefore
 * cannot live in the fixed command table above.
 * @return 0 on success, -1 on failure
 */
int intercom_send_frame(unsigned char cmd, unsigned char data);

/**
 * Cleanup intercom module
 */
void intercom_cleanup(void);

#endif // INTERCOM_H
