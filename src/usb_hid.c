/* HID class for the Nations USB driver: joystick with 4 axes and 64 buttons, polled at 1000 Hz, plus a
   keyboard. Buttons from inputs_hw.c, Z and Rx from the bottom paddles (paddles_hw.c), Y from the dual
   clutch, X at 0. SimHub LED packets arrive on endpoint 2 (OUT), are parsed by simhub_logic.c and copied into
   the LED table (leds_hw.c sends it to the chip from the main loop). Stored colors are recorded and played at
   each start of frame by colors.c, here, like SimHub packets. Feature reports: 0x80 (80 0C 54 asks for the
   Simagic bootloader, done by the main loop once the request completes), 0x81 (paddle values and calibration;
   commands passed to the main loop), 0x82/0x83 (Mode 1 keys), 0x84 (LED colors and pressed buttons). In Mode
   1 the keyboard report replaces the joystick report on endpoint 1 whenever it changes. */

#include "usb_hid.h"

#include <stddef.h>

#include "bootloader_logic.h"
#include "colors.h"
#include "inputs_hw.h"
#include "keys_logic.h"
#include "leds_hw.h"
#include "paddles_hw.h"
#include "settings_logic.h"
#include "simhub_logic.h"
#include "usb_desc.h"
#include "usb_lib.h"

#define HID_DESC_TYPE_HID    0x21u
#define HID_DESC_TYPE_REPORT 0x22u

#define HID_REPORT_TYPE_INPUT   0x01u
#define HID_REPORT_TYPE_FEATURE 0x03u

#define REPORT_AXIS_Y_OFFSET  3u /* 16-bit axes, low byte first: X 1-2, Y 3-4, Z 5-6, Rx 7-8 */
#define REPORT_AXIS_Z_OFFSET  5u
#define REPORT_AXIS_RX_OFFSET 7u
#define REPORT_BUTTONS_OFFSET 9u /* bytes 9-16, button 1 = bit 0 of byte 9 */

#define HID_REQ_GET_REPORT   0x01u
#define HID_REQ_SET_REPORT   0x09u
#define HID_REQ_SET_IDLE     0x0Au
#define HID_REQ_SET_PROTOCOL 0x0Bu

#define USB_DISCONNECT_MS 50u /* D+ pull-up off at startup, see usb_hid_start */

/* Expected by the driver (usb_regs.h): last value read from USB_STS. */
__IO uint16_t wIstr;

static uint8_t s_report[HID_REPORT_SIZE] = {HID_REPORT_ID};

/* Mode 1 keys, written one by one by the main loop (usb_hid_set_keys) and read here at each report. s_kb:
   last keyboard report sent. */
static volatile uint16_t s_keys[KEYS_COUNT];
static uint8_t s_kb[KB_REPORT_SIZE] = {KB_REPORT_ID};
static uint8_t s_keys_tx[KEYS_REPORT_SIZE];
static uint8_t s_leds_tx[LEDS_REPORT_SIZE];
static uint32_t s_pressed; /* buttons seen pressed since the last read of report 0x84 */
static USB_OneDescriptor s_leds_tx_data = {s_leds_tx, LEDS_REPORT_SIZE};
static USB_OneDescriptor s_keys_tx_data = {s_keys_tx, KEYS_REPORT_SIZE};

/* All SimHub state lives in the USB interrupt (receive, start of frame, reset, suspend). */
static simhub_t s_simhub;
static uint8_t s_rx[EP2_MAX_PACKET];

/* USB_CopyPMAToUserBuf writes 16-bit words ((len + 1) / 2 of them): with an even size and len at most that
   size, nothing lands past s_rx. */
_Static_assert(sizeof(s_rx) % 2u == 0u, "s_rx has an even size");

/* Received feature reports (0x80 bootloader, 0x81 commands), copied here by the driver (DataStageOut,
   USB_CopyPMAToUserBuf) in 16-bit words: s_cmd_data announces wLength bytes, at most sizeof(s_cmd), which is
   even. Windows may pad report 0x80 to the largest feature report (40 bytes), so it is accepted from 11 to
   sizeof(s_cmd) bytes; only the first 3 matter. s_cmd_pending: an accepted SET_REPORT waits for its status
   stage; s_cmd_id: its ID; s_boot: request for the main loop. */
static uint8_t s_cmd[CAL_REPORT_SIZE];
static USB_OneDescriptor s_cmd_data = {s_cmd, 0};
static bool s_cmd_pending;
static uint8_t s_cmd_id;
static volatile bool s_boot;
static volatile bool s_configured; /* the PC configured the device at least once */
_Static_assert(sizeof(s_cmd) % 2u == 0u && sizeof(s_cmd) >= BOOTLOADER_REPORT_SIZE, "s_cmd has an even size");

/* Command box for the main loop: the interrupt writes s_cal_box* only while s_cal_cmd is 0, and s_cal_cmd
   last; the main loop sets it back to 0 after reading them. A command arriving while another waits gets
   CAL_RESULT_BUSY at once and the plugin resends it. s_cal_ack: answer to the last command, number in the low
   byte and result in the high byte, written together (one 16-bit store) by the interrupt or the main loop. */
static volatile uint8_t s_cal_cmd;
static volatile uint16_t s_cal_box[PADDLE_CAL_WORDS];
static volatile uint8_t s_cal_box_seq;
static volatile uint8_t s_cal_box_arg;  /* command argument (byte 3) */
static volatile uint16_t s_cal_box_key; /* KEY: the key */
static volatile uint32_t s_cal_read_ms; /* inputs_ms() of the last GET_REPORT 0x81 (plugin present) */
static uint8_t s_cal_taken_seq;         /* number of the command the main loop took */
static volatile uint16_t s_cal_ack;
static volatile uint8_t s_cal_count;    /* commands handled */
static volatile bool s_cal_saved;       /* a valid calibration is saved */
static volatile bool s_cal_unsaved;     /* the calibration in use was tried and not saved */
static volatile uint8_t s_colors_flags; /* CAL_FLAG_COLORS, CAL_FLAG_RECORDING, CAL_FLAG_REC_FAIL */
/* Report 0x81, filled at GET_REPORT time and sent by the driver. */
static uint8_t s_cal_tx[CAL_REPORT_SIZE];
static USB_OneDescriptor s_cal_tx_data = {s_cal_tx, CAL_REPORT_SIZE};
/* Packet memory: the buffer table (8 bytes per endpoint), then buffers that do not overlap. */
_Static_assert(8u * EP_NUM <= ENDP0_RXADDR, "buffer table");
_Static_assert(ENDP0_RXADDR + EP0_MAX_PACKET <= ENDP0_TXADDR, "EP0 RX");
_Static_assert(ENDP0_TXADDR + EP0_MAX_PACKET <= ENDP2_RXADDR, "EP0 TX");
_Static_assert(ENDP2_RXADDR + EP2_MAX_PACKET <= ENDP1_TXADDR, "EP2 RX");

/* The driver wants non-const pointers; it only reads these descriptors. */
static USB_OneDescriptor s_device_desc = {(uint8_t *)usb_device_desc, DEVICE_DESC_SIZE};
static USB_OneDescriptor s_config_desc = {(uint8_t *)usb_config_desc, CONFIG_DESC_SIZE};
static USB_OneDescriptor s_hid_desc = {(uint8_t *)&usb_config_desc[HID_DESC_OFFSET], HID_DESC_SIZE};
static USB_OneDescriptor s_report_desc = {(uint8_t *)usb_report_desc, REPORT_DESC_SIZE};
static USB_OneDescriptor s_report_data = {s_report, HID_REPORT_SIZE};
static USB_OneDescriptor s_kb_data = {s_kb, KB_REPORT_SIZE};

/* The main loop reads the LED table while this writes it: at worst one refresh mixes two frames, and the next
   one, 1 ms later, is right. */
static void apply_simhub(simhub_action_t action)
{
    if (action == SIMHUB_SHOW) {
        simhub_copy(&s_simhub, g_led_rgb);
    } else if (action == SIMHUB_RELEASE && !colors_show(g_led_rgb)) {
        leds_default(g_led_rgb);
    }
}

/* Packet received on endpoint 2: read it, then re-arm the endpoint unless the device was just unconfigured.
 */
static void receive_leds(void)
{
    uint16_t len = USB_GetEpRxCnt(ENDP2);
    if (len <= sizeof(s_rx)) {
        USB_CopyPMAToUserBuf(s_rx, ENDP2_RXADDR, len);
        apply_simhub(simhub_packet(&s_simhub, s_rx, len, inputs_ms()));
    }
    if (pInformation->CurrentConfiguration != 0) {
        SetEPRxStatus(ENDP2, EP_RX_VALID);
    }
}

/* Next LED packet expected as DATA0, endpoint 2 armed. */
static void arm_leds_endpoint(void)
{
    USB_ClrDattogRx(ENDP2);
    SetEPRxStatus(ENDP2, EP_RX_VALID);
}

static void copy_keys(uint16_t keys[KEYS_COUNT])
{
    for (unsigned i = 0; i < KEYS_COUNT; i++) {
        keys[i] = s_keys[i];
    }
}

/* Called again as soon as the PC read the previous report: 1000 reports/s at bInterval = 1. A keyboard change
   goes first; the joystick report follows 1 ms later. */
static void send_report(void)
{
    uint16_t y = inputs_axis_y();
    uint16_t z = paddles_axis_z();
    uint16_t rx = paddles_axis_rx();
    s_report[REPORT_AXIS_Y_OFFSET] = (uint8_t)y;
    s_report[REPORT_AXIS_Y_OFFSET + 1u] = (uint8_t)(y >> 8);
    s_report[REPORT_AXIS_Z_OFFSET] = (uint8_t)z;
    s_report[REPORT_AXIS_Z_OFFSET + 1u] = (uint8_t)(z >> 8);
    s_report[REPORT_AXIS_RX_OFFSET] = (uint8_t)rx;
    s_report[REPORT_AXIS_RX_OFFSET + 1u] = (uint8_t)(rx >> 8);

    uint8_t pos = inputs_switch();
    uint32_t buttons[2];
    buttons_layer(inputs_buttons(), pos, buttons);
    s_pressed |= inputs_buttons();
    uint16_t keys[KEYS_COUNT];
    copy_keys(keys);
    uint8_t kb[KB_REPORT_SIZE];
    buttons[0] = keys_report(buttons[0], pos, keys, kb);
    for (unsigned i = 0; i < 8u; i++) {
        s_report[REPORT_BUTTONS_OFFSET + i] = (uint8_t)(buttons[i / 4u] >> (8u * (i % 4u)));
    }
    bool kb_changed = false;
    for (unsigned i = 0; i < KB_REPORT_SIZE; i++) {
        if (kb[i] != s_kb[i]) {
            kb_changed = true;
            s_kb[i] = kb[i];
        }
    }
    if (kb_changed) {
        USB_SilWrite(EP1_IN, s_kb, KB_REPORT_SIZE);
    } else {
        USB_SilWrite(EP1_IN, s_report, HID_REPORT_SIZE);
    }
    SetEPTxStatus(ENDP1, EP_TX_VALID);
}

static void hid_init(void)
{
    pInformation->CurrentConfiguration = 0;

    /* Leave power down, then force a peripheral reset. */
    _SetCNTR(CTRL_FRST);
    for (volatile uint32_t i = 0; i < 200u; i++) {
        /* > 1 us at 144 MHz (transceiver startup time) */
    }
    wInterrupt_Mask = 0;
    _SetCNTR(wInterrupt_Mask);
    _SetISTR(0);

    USB_SilInit(); /* enables the IMR_MSK interrupts */
}

static void hid_reset(void)
{
    pInformation->CurrentConfiguration = 0;
    pInformation->CurrentInterface = 0;
    pInformation->CurrentFeature = usb_config_desc[7]; /* bmAttributes */

    USB_SetBuftab(BTABLE_ADDRESS);

    USB_SetEpType(ENDP0, EP_CONTROL);
    SetEPTxStatus(ENDP0, EP_TX_STALL);
    USB_SetEpRxAddr(ENDP0, ENDP0_RXADDR);
    USB_SetEpTxAddr(ENDP0, ENDP0_TXADDR);
    USB_ClrStsOut(ENDP0);
    USB_SetEpRxCnt(ENDP0, EP0_MAX_PACKET);
    USB_SetEpRxValid(ENDP0);

    USB_SetEpType(ENDP1, EP_INTERRUPT);
    USB_SetEpTxAddr(ENDP1, ENDP1_TXADDR);
    USB_SetEpTxCnt(ENDP1, HID_REPORT_SIZE);
    SetEPRxStatus(ENDP1, EP_RX_DIS);
    SetEPTxStatus(ENDP1, EP_TX_NAK);

    USB_SetEpType(ENDP2, EP_INTERRUPT);
    USB_SetEpRxAddr(ENDP2, ENDP2_RXADDR);
    USB_SetEpRxCnt(ENDP2, EP2_MAX_PACKET);
    SetEPTxStatus(ENDP2, EP_TX_DIS);
    SetEPRxStatus(ENDP2, EP_RX_NAK); /* armed by SET_CONFIGURATION */

    USB_SetDeviceAddress(0);
    apply_simhub(simhub_release(&s_simhub));
    s_cmd_pending = false;
    for (unsigned i = 1; i < KB_REPORT_SIZE; i++) {
        s_kb[i] = 0; /* a PC that just reconfigured the device sees no key down */
    }
}

/* Status stage (IN) of a finished request: the PC is done sending. If it was our SET_REPORT, handle the
 * report. */
static void hid_status_in(void)
{
    /* Standard requests (SET_CONFIGURATION, CLEAR_FEATURE...) skip hid_data_setup, so check that the finished
       request really is a class SET_REPORT. */
    if (s_cmd_pending && pInformation->bRequest == HID_REQ_SET_REPORT
        && Type_Recipient == (CLASS_REQUEST | INTERFACE_RECIPIENT)) {
        s_cmd_pending = false;
        uint16_t len = s_cmd_data.Descriptor_Size;
        uint8_t cmd = 0;
        uint8_t seq = 0;
        uint8_t arg = 0;
        uint16_t key = KEYS_NONE;
        paddles_cal_t cal = {{0, 0, 0, 0}, {0, 0, 0, 0}, {0, 0}, {0, 0}}; /* REVERT leaves it empty */
        if (s_cmd_id == BOOTLOADER_REPORT_ID && bootloader_is_request(s_cmd, len)) {
            s_boot = true;
        } else if (s_cmd_id == CAL_REPORT_ID) {
            cal_parse_t parsed = cal_report_parse(s_cmd, len, &cmd, &cal, &arg, &key, &seq);
            if (parsed == CAL_PARSE_OK && s_cal_cmd == 0u) {
                uint16_t w[PADDLE_CAL_WORDS];
                paddles_cal_to_words(&cal, w);
                for (unsigned i = 0; i < PADDLE_CAL_WORDS; i++) {
                    s_cal_box[i] = w[i];
                }
                s_cal_box_seq = seq;
                s_cal_box_arg = arg;
                s_cal_box_key = key;
                s_cal_cmd = cmd;
            } else if (parsed == CAL_PARSE_OK) {
                s_cal_ack = (uint16_t)(seq | (CAL_RESULT_BUSY << 8));
            } else if (parsed == CAL_PARSE_REFUSED) {
                s_cal_ack = (uint16_t)(seq | (CAL_RESULT_REFUSED << 8));
            }
        }
    }
}

static void hid_set_configuration(void)
{
    if (pInformation->CurrentConfiguration != 0) {
        s_configured = true;
        /* A repeated SET_CONFIGURATION must not overwrite a report being sent. */
        if (USB_GetEpTxSts(ENDP1) != EP_TX_VALID) {
            USB_ClrDattogTx(ENDP1); /* first report as DATA0 */
            send_report();
        }
        arm_leds_endpoint(); /* an OUT endpoint can always restart at DATA0 */
    } else {
        SetEPTxStatus(ENDP1, EP_TX_NAK);
        SetEPRxStatus(ENDP2, EP_RX_NAK);
        apply_simhub(simhub_release(&s_simhub));
    }
}

/* CLEAR_FEATURE(ENDPOINT_HALT) on endpoint 2, sent by Windows when it resets the pipe: the spec wants DATA0
   even if the endpoint was not halted, which the driver only does when it was. Called after the driver's own
   checks. */
static void hid_clear_feature(void)
{
    if (Type_Recipient == (STANDARD_REQUEST | ENDPOINT_RECIPIENT) && pInformation->USBwIndex0 == EP2_OUT) {
        arm_leds_endpoint();
    }
}

static uint8_t *get_device_desc(uint16_t length)
{
    return Standard_GetDescriptorData(length, &s_device_desc);
}

static uint8_t *get_config_desc(uint16_t length)
{
    return Standard_GetDescriptorData(length, &s_config_desc);
}

static uint8_t *get_string_desc(uint16_t length)
{
    uint8_t index = pInformation->USBwValue0;
    if (index >= USB_STRING_COUNT) {
        pInformation->Ctrl_Info.Usb_wLength = 0; /* the driver answers with a STALL */
        return NULL;
    }
    USB_OneDescriptor desc = {(uint8_t *)usb_string_desc[index], usb_string_desc_size[index]};
    return Standard_GetDescriptorData(length, &desc);
}

static uint8_t *get_hid_desc(uint16_t length)
{
    return Standard_GetDescriptorData(length, &s_hid_desc);
}

static uint8_t *get_report_desc(uint16_t length)
{
    return Standard_GetDescriptorData(length, &s_report_desc);
}

static uint8_t *get_report(uint16_t length)
{
    return Standard_GetDescriptorData(length, &s_report_data);
}

static uint8_t *get_kb(uint16_t length)
{
    return Standard_GetDescriptorData(length, &s_kb_data);
}

/* Report 0x84 for the plugin. */
static uint8_t *get_leds_tx(uint16_t length)
{
    return Standard_GetDescriptorData(length, &s_leds_tx_data);
}

/* Report 0x82 or 0x83 for the plugin. */
static uint8_t *get_keys_tx(uint16_t length)
{
    return Standard_GetDescriptorData(length, &s_keys_tx_data);
}

/* Report 0x81 for the plugin. */
static uint8_t *get_cal_tx(uint16_t length)
{
    return Standard_GetDescriptorData(length, &s_cal_tx_data);
}

/* Where the driver copies a received feature report (at most sizeof(s_cmd) bytes, checked at SETUP). */
static uint8_t *get_cmd(uint16_t length)
{
    return Standard_GetDescriptorData(length, &s_cmd_data);
}

/* Prepares a data stage: the driver calls copy for each packet. copy(0) would only return the total size
   through Standard_GetDescriptorData(0, desc), so that is called directly (the barrier refuses calls through
   pointers in our code). desc must be the one copy uses. */
static USB_Result start_copy(uint8_t *(*copy)(uint16_t), USB_OneDescriptor *desc)
{
    pInformation->Ctrl_Info.CopyData = copy;
    pInformation->Ctrl_Info.Usb_wOffset = 0;
    Standard_GetDescriptorData(0, desc);
    return Success;
}

static USB_Result hid_data_setup(uint8_t request)
{
    s_cmd_pending = false; /* a new request cancels a SET_REPORT left without status stage */
    if (pInformation->USBwIndex0 != 0) {
        return UnSupport; /* single interface */
    }

    if (request == GET_DESCRIPTOR && Type_Recipient == (STANDARD_REQUEST | INTERFACE_RECIPIENT)) {
        if (pInformation->USBwValue1 == HID_DESC_TYPE_REPORT) {
            return start_copy(get_report_desc, &s_report_desc);
        }
        if (pInformation->USBwValue1 == HID_DESC_TYPE_HID) {
            return start_copy(get_hid_desc, &s_hid_desc);
        }
    } else if (request == HID_REQ_GET_REPORT && Type_Recipient == (CLASS_REQUEST | INTERFACE_RECIPIENT)
               && pInformation->USBwValue1 == HID_REPORT_TYPE_INPUT
               && pInformation->USBwValue0 == HID_REPORT_ID) {
        return start_copy(get_report, &s_report_data);
    } else if (request == HID_REQ_GET_REPORT && Type_Recipient == (CLASS_REQUEST | INTERFACE_RECIPIENT)
               && pInformation->USBwValue1 == HID_REPORT_TYPE_INPUT
               && pInformation->USBwValue0 == KB_REPORT_ID) {
        return start_copy(get_kb, &s_kb_data);
    } else if (request == HID_REQ_GET_REPORT && Type_Recipient == (CLASS_REQUEST | INTERFACE_RECIPIENT)
               && pInformation->USBwValue1 == HID_REPORT_TYPE_FEATURE
               && (pInformation->USBwValue0 == KEYS_REPORT_ID_LOW
                   || pInformation->USBwValue0 == KEYS_REPORT_ID_HIGH)) {
        uint16_t keys[KEYS_COUNT];
        copy_keys(keys);
        keys_report_build(s_keys_tx, pInformation->USBwValue0, keys);
        return start_copy(get_keys_tx, &s_keys_tx_data);
    } else if (request == HID_REQ_GET_REPORT && Type_Recipient == (CLASS_REQUEST | INTERFACE_RECIPIENT)
               && pInformation->USBwValue1 == HID_REPORT_TYPE_FEATURE
               && pInformation->USBwValue0 == LEDS_REPORT_ID) {
        volatile uint8_t rgb[LED_COUNT][3];
        leds_shown(rgb);
        leds_report_build(s_leds_tx, rgb, s_pressed | inputs_buttons());
        s_pressed = 0;
        return start_copy(get_leds_tx, &s_leds_tx_data);
    } else if (request == HID_REQ_GET_REPORT && Type_Recipient == (CLASS_REQUEST | INTERFACE_RECIPIENT)
               && pInformation->USBwValue1 == HID_REPORT_TYPE_FEATURE
               && pInformation->USBwValue0 == CAL_REPORT_ID) {
        uint16_t raw[PADDLE_COUNT];
        paddles_cal_t cal;
        paddles_raw(raw);
        uint8_t flags = paddles_cal_in_use(&cal) ? CAL_FLAG_MANUAL : 0u;
        if (s_cal_saved) {
            flags |= CAL_FLAG_SAVED;
        }
        if (s_cal_unsaved) {
            flags |= CAL_FLAG_UNSAVED;
        }
        if (inputs_setting()) {
            flags |= CAL_FLAG_SETTING;
        }
        if (inputs_plugin_setting()) {
            flags |= CAL_FLAG_PLUGIN;
        }
        flags |= s_colors_flags;
        s_cal_read_ms = inputs_ms();
        uint16_t ack = s_cal_ack;
        cal_report_build(s_cal_tx, flags, raw, &cal, s_cal_count, (uint8_t)(ack >> 8), (uint8_t)(ack & 0xFFu),
                         inputs_bite(), inputs_switch());
        return start_copy(get_cal_tx, &s_cal_tx_data);
    } else if (request == HID_REQ_SET_REPORT && Type_Recipient == (CLASS_REQUEST | INTERFACE_RECIPIENT)
               && pInformation->USBwValue1 == HID_REPORT_TYPE_FEATURE
               && pInformation->USBwLength <= sizeof(s_cmd)
               && ((pInformation->USBwValue0 == BOOTLOADER_REPORT_ID
                    && pInformation->USBwLength >= BOOTLOADER_REPORT_SIZE)
                   || (pInformation->USBwValue0 == CAL_REPORT_ID
                       && pInformation->USBwLength == CAL_REPORT_SIZE))) {
        /* The driver expects as many bytes as s_cmd_data announces, ignoring wLength (DataStageOut): announce
           wLength, bounded above by the size of s_cmd. */
        for (unsigned i = 0; i < sizeof(s_cmd); i++) {
            s_cmd[i] = 0;
        }
        s_cmd_data.Descriptor_Size = pInformation->USBwLength;
        s_cmd_id = pInformation->USBwValue0;
        s_cmd_pending = true;
        return start_copy(get_cmd, &s_cmd_data);
    }
    return UnSupport;
}

static USB_Result hid_nodata_setup(uint8_t request)
{
    s_cmd_pending = false;
    if (pInformation->USBwIndex0 != 0) {
        return UnSupport; /* single interface */
    }
    if (Type_Recipient == (CLASS_REQUEST | INTERFACE_RECIPIENT)
        && (request == HID_REQ_SET_IDLE || request == HID_REQ_SET_PROTOCOL)) {
        return Success; /* nothing to set: a report goes out at every poll */
    }
    return UnSupport;
}

static USB_Result hid_get_interface_setting(uint8_t interface, uint8_t alternate_setting)
{
    return (interface == 0 && alternate_setting == 0) ? Success : UnSupport;
}

/* Tables the Nations driver expects. */

USB_Device Device_Table = {EP_NUM, 1};

DEVICE_PROP Device_Property = {
    hid_init,
    hid_reset,
    hid_status_in,  /* Process_Status_IN */
    USB_ProcessNop, /* Process_Status_OUT */
    hid_data_setup,
    hid_nodata_setup,
    hid_get_interface_setting,
    get_device_desc,
    get_config_desc,
    get_string_desc,
    NULL, /* RxEP_buffer, unused */
    EP0_MAX_PACKET,
};

USER_STANDARD_REQUESTS User_Standard_Requests = {
    USB_ProcessNop,        /* GetConfiguration */
    hid_set_configuration, /* SetConfiguration */
    USB_ProcessNop,        /* GetInterface */
    USB_ProcessNop,        /* SetInterface */
    USB_ProcessNop,        /* GetStatus */
    hid_clear_feature,     /* ClearFeature */
    USB_ProcessNop,        /* SetEndPointFeature */
    USB_ProcessNop,        /* SetDeviceFeature */
    USB_ProcessNop,        /* SetDeviceAddress */
};

/* Indexed by endpoint number - 1 (usb_int.c). */
void (*pEpInt_IN[7])(void) = {
    [ENDP1 - 1] = send_report,    [ENDP2 - 1] = USB_ProcessNop, [ENDP3 - 1] = USB_ProcessNop,
    [ENDP4 - 1] = USB_ProcessNop, [ENDP5 - 1] = USB_ProcessNop, [ENDP6 - 1] = USB_ProcessNop,
    [ENDP7 - 1] = USB_ProcessNop,
};

void (*pEpInt_OUT[7])(void) = {
    [ENDP1 - 1] = USB_ProcessNop, [ENDP2 - 1] = receive_leds,   [ENDP3 - 1] = USB_ProcessNop,
    [ENDP4 - 1] = USB_ProcessNop, [ENDP5 - 1] = USB_ProcessNop, [ENDP6 - 1] = USB_ProcessNop,
    [ENDP7 - 1] = USB_ProcessNop,
};

void USB_LP_CAN1_RX0_IRQHandler(void);
void USB_LP_CAN1_RX0_IRQHandler(void)
{
    wIstr = _GetISTR();

    if (wIstr & STS_CTRS & wInterrupt_Mask) {
        USB_CorrectTransferLp();
    }
    if (wIstr & STS_RST & wInterrupt_Mask) {
        _SetISTR((uint16_t)CLR_RST);
        hid_reset(); /* = Device_Property.Reset, called directly (no call through a pointer) */
    }
    /* Start of frame: one per ms while the bus is alive, even if the PC stops polling. Drives the SimHub
       timeout and the stored colors. */
    if (wIstr & STS_SOF & wInterrupt_Mask) {
        _SetISTR((uint16_t)CLR_SOF);
        apply_simhub(simhub_tick(&s_simhub, inputs_ms()));
        colors_tick(s_simhub.active);
    }
    /* Bus suspended (PC asleep or off, USB still powered): no more SimHub. The peripheral is not put in low
       power, so it resumes by itself when the bus comes back. */
    if (wIstr & STS_SUSPD & wInterrupt_Mask) {
        _SetISTR((uint16_t)CLR_SUSPD);
        apply_simhub(simhub_release(&s_simhub));
    }
}

void usb_hid_disconnect(void)
{
    /* After an update the bootloader jumps here with its USB still running (interrupts set, flags pending, D+
       pull-up on). Reset the peripheral through the RCC and drop the pull-up: the PC sees an unplug and finds
       the wheel again instead of keeping GT4BOOT. No effect on a normal boot. */
    RCC_EnableAPB1PeriphReset(RCC_APB1_PERIPH_USB, ENABLE);
    RCC_EnableAPB1PeriphReset(RCC_APB1_PERIPH_USB, DISABLE);
    _DisPortPullup();
    /* The bootloader leaves the USB clock on: turn it off so board_init_usb sets the divider first, as on a
       cold boot (the divider cannot change while the clock runs). */
    RCC_EnableAPB1PeriphClk(RCC_APB1_PERIPH_USB, DISABLE);
}

void usb_hid_start(void)
{
    simhub_init(&s_simhub);
    /* Keep the pull-up off (usb_hid_disconnect) for at least USB_DISCONNECT_MS; SysTick runs (inputs_start).
     */
    uint32_t start = inputs_ms();
    while (inputs_ms() - start < USB_DISCONNECT_MS) {
    }
    USB_Init(); /* calls hid_init, then turns on the internal D+ pull-up */
    /* Only after USB_Init: before, the peripheral is not set up. */
    NVIC_SetPriority(USB_LP_CAN1_RX0_IRQn, 1);
    NVIC_EnableIRQ(USB_LP_CAN1_RX0_IRQn);
}

bool usb_hid_boot_requested(void)
{
    return s_boot;
}

bool usb_hid_configured(void)
{
    return s_configured;
}

bool usb_hid_cal_take(uint8_t *cmd, paddles_cal_t *c, uint8_t *arg, uint16_t *key)
{
    uint8_t pending = s_cal_cmd;
    if (pending == 0u) {
        return false;
    }
    uint16_t w[PADDLE_CAL_WORDS];
    for (unsigned i = 0; i < PADDLE_CAL_WORDS; i++) {
        w[i] = s_cal_box[i];
    }
    paddles_cal_from_words(w, c);
    s_cal_taken_seq = s_cal_box_seq;
    *arg = s_cal_box_arg;
    *key = s_cal_box_key;
    *cmd = pending;
    s_cal_cmd = 0;
    return true;
}

void usb_hid_cal_done(uint8_t result, bool saved, bool unsaved)
{
    s_cal_saved = saved;
    s_cal_unsaved = unsaved;
    s_cal_count = (uint8_t)(s_cal_count + 1u);
    s_cal_ack = (uint16_t)(s_cal_taken_seq | (result << 8)); /* last: the state above is already up to date */
}

void usb_hid_set_saved(bool saved)
{
    s_cal_saved = saved;
}

uint32_t usb_hid_cal_read_ms(void)
{
    return s_cal_read_ms;
}

void usb_hid_set_colors_flags(uint8_t flags)
{
    s_colors_flags = flags;
}

bool usb_hid_simhub_active(void)
{
    return s_simhub.active; /* read at each call: this function sits in another file than the loop */
}

void usb_hid_set_keys(const uint16_t keys[KEYS_COUNT])
{
    for (unsigned i = 0; i < KEYS_COUNT; i++) {
        s_keys[i] = keys[i];
    }
}
