#include "usb_cdc.h"

#include "CH58x_common.h"

#define USB_CDC_RX_BUFFER_SIZE 256u
#define USB_CDC_EP_SIZE         64u
#define USB_CDC_LINE_CODING_SIZE 7u
#define USB_CDC_GET_LINE_CODING 0x21u
#define USB_CDC_SET_LINE_CODING 0x20u
#define USB_CDC_SET_CONTROL_LINE_STATE 0x22u
#define USB_CDC_SEND_BREAK 0x23u

__attribute__((aligned(4))) static uint8_t g_ep0_buffer[64];
__attribute__((aligned(4))) static uint8_t g_ep1_buffer[64 + 64];
__attribute__((aligned(4))) static uint8_t g_ep2_buffer[64 + 64];
__attribute__((aligned(4))) static uint8_t g_ep3_buffer[64 + 64];

static uint8_t g_usb_configuration;
static uint8_t g_usb_ready;
static uint8_t g_usb_setup_code;
static uint16_t g_usb_setup_length;
static const uint8_t *g_usb_descriptor;

static uint8_t g_usb_dtr;
static uint8_t g_usb_rts;
static uint8_t g_usb_line_coding[USB_CDC_LINE_CODING_SIZE] = {
    0x00, 0xC2, 0x01, 0x00, 0x00, 0x00, 0x08
};

static uint8_t g_usb_rx_buffer[USB_CDC_RX_BUFFER_SIZE];
static uint16_t g_usb_rx_head;
static uint16_t g_usb_rx_tail;

static const uint8_t g_usb_device_descriptor[18] = {
    0x12, 0x01, 0x10, 0x01,
    0x02, 0x00, 0x00, USB_CDC_EP_SIZE,
    0x83, 0x04, 0x40, 0x57,
    0x00, 0x01, 0x00, 0x01,
    0x00, 0x01
};

static const uint8_t g_usb_config_descriptor[75] = {
    0x09, 0x02, 0x4B, 0x00, 0x02, 0x01, 0x00, 0x80, 0x32,

    0x08, 0x0B, 0x00, 0x02, 0x02, 0x02, 0x01, 0x00,

    0x09, 0x04, 0x00, 0x00, 0x01, 0x02, 0x02, 0x01, 0x00,
    0x05, 0x24, 0x00, 0x10, 0x01,
    0x05, 0x24, 0x01, 0x00, 0x01,
    0x04, 0x24, 0x02, 0x02,
    0x05, 0x24, 0x06, 0x00, 0x01,
    0x07, 0x05, 0x81, 0x03, 0x08, 0x00, 0xFF,

    0x09, 0x04, 0x01, 0x00, 0x02, 0x0A, 0x00, 0x00, 0x00,
    0x07, 0x05, 0x02, 0x02, USB_CDC_EP_SIZE, 0x00, 0x00,
    0x07, 0x05, 0x82, 0x02, USB_CDC_EP_SIZE, 0x00, 0x00
};

static const uint8_t g_usb_language_descriptor[4] = {
    0x04, 0x03, 0x09, 0x04
};

static const uint8_t g_usb_manufacturer_descriptor[18] = {
    0x12, 0x03,
    'S', 0, 'm', 0, 'a', 0, 'r', 0, 't', 0, 'B', 0, 'a', 0, 'r', 0
};

static const uint8_t g_usb_product_descriptor[26] = {
    0x1A, 0x03,
    'S', 0, 'm', 0, 'a', 0, 'r', 0, 't', 0, 'B', 0, 'a', 0, 'r', 0,
    ' ', 0, 'C', 0, 'D', 0, 'C', 0
};

static const uint8_t g_usb_serial_descriptor[22] = {
    0x16, 0x03,
    'S', 0, 'M', 0, 'A', 0, 'R', 0, 'T', 0, 'B', 0, 'A', 0, 'R', 0,
    '-', 0, '1', 0
};

static uint16_t usb_cdc_rx_count(void)
{
    if (g_usb_rx_head >= g_usb_rx_tail) {
        return (uint16_t)(g_usb_rx_head - g_usb_rx_tail);
    }
    return (uint16_t)(USB_CDC_RX_BUFFER_SIZE - g_usb_rx_tail + g_usb_rx_head);
}

static void usb_cdc_rx_push(const uint8_t *data, uint16_t length)
{
    uint16_t i;

    for (i = 0; i < length; i++) {
        uint16_t next = (uint16_t)((g_usb_rx_head + 1u) % USB_CDC_RX_BUFFER_SIZE);
        if (next == g_usb_rx_tail) {
            g_usb_rx_tail = (uint16_t)((g_usb_rx_tail + 1u) % USB_CDC_RX_BUFFER_SIZE);
        }
        g_usb_rx_buffer[g_usb_rx_head] = data[i];
        g_usb_rx_head = next;
    }
}

void usb_cdc_init(void)
{
    pEP0_RAM_Addr = g_ep0_buffer;
    pEP1_RAM_Addr = g_ep1_buffer;
    pEP2_RAM_Addr = g_ep2_buffer;
    pEP3_RAM_Addr = g_ep3_buffer;

    g_usb_configuration = 0;
    g_usb_ready = 0;
    g_usb_rx_head = 0;
    g_usb_rx_tail = 0;
    g_usb_dtr = 0;
    g_usb_rts = 0;

    USB_DeviceInit();
    PFIC_EnableIRQ(USB_IRQn);
}

void usb_cdc_poll(void)
{
}

int usb_cdc_available(void)
{
    return usb_cdc_rx_count();
}

int usb_cdc_host_opened(void)
{
    return g_usb_ready && g_usb_dtr;
}

int usb_cdc_read(uint8_t *data, uint16_t length)
{
    uint16_t count = 0;

    while (count < length && usb_cdc_rx_count()) {
        data[count++] = g_usb_rx_buffer[g_usb_rx_tail];
        g_usb_rx_tail = (uint16_t)((g_usb_rx_tail + 1u) % USB_CDC_RX_BUFFER_SIZE);
    }
    return (int)count;
}

int usb_cdc_write(const uint8_t *data, uint16_t length)
{
    uint16_t offset = 0;

    if (!usb_cdc_host_opened()) {
        return (int)length;
    }

    while (offset < length) {
        uint16_t chunk = (uint16_t)(length - offset);
        uint32_t timeout = 100000;

        if (chunk > USB_CDC_EP_SIZE) {
            chunk = USB_CDC_EP_SIZE;
        }

        while (((R8_UEP2_CTRL & MASK_UEP_T_RES) != UEP_T_RES_NAK) && timeout--) {
            __asm volatile("nop");
        }
        if ((R8_UEP2_CTRL & MASK_UEP_T_RES) != UEP_T_RES_NAK) {
            return (int)offset;
        }

        memcpy(pEP2_IN_DataBuf, &data[offset], chunk);
        DevEP2_IN_Deal((uint8_t)chunk);
        offset = (uint16_t)(offset + chunk);
    }
    return (int)offset;
}

int _write(int fd, char *buf, int size)
{
    (void)fd;
    return usb_cdc_write((const uint8_t *)buf, (uint16_t)size);
}

static void usb_cdc_handle_ep2_out(uint8_t length)
{
    if (length > USB_CDC_EP_SIZE) {
        length = USB_CDC_EP_SIZE;
    }
    usb_cdc_rx_push(pEP2_OUT_DataBuf, length);
}

void USB_DevTransProcess(void)
{
    uint8_t intflag = R8_USB_INT_FG;
    uint8_t errflag = 0;
    uint8_t length;

    if (intflag & RB_UIF_TRANSFER) {
        if ((R8_USB_INT_ST & MASK_UIS_TOKEN) != MASK_UIS_TOKEN) {
            switch (R8_USB_INT_ST & (MASK_UIS_TOKEN | MASK_UIS_ENDP)) {
            case UIS_TOKEN_IN:
                switch (g_usb_setup_code) {
                case USB_GET_DESCRIPTOR:
                case USB_CDC_GET_LINE_CODING:
                    length = g_usb_setup_length >= USB_CDC_EP_SIZE
                                 ? USB_CDC_EP_SIZE
                                 : g_usb_setup_length;
                    memcpy(pEP0_DataBuf, g_usb_descriptor, length);
                    g_usb_setup_length = (uint16_t)(g_usb_setup_length - length);
                    g_usb_descriptor += length;
                    R8_UEP0_T_LEN = length;
                    R8_UEP0_CTRL ^= RB_UEP_T_TOG;
                    break;
                case USB_SET_ADDRESS:
                    R8_USB_DEV_AD = (R8_USB_DEV_AD & RB_UDA_GP_BIT) | g_usb_setup_length;
                    R8_UEP0_CTRL = UEP_R_RES_ACK | UEP_T_RES_NAK;
                    break;
                default:
                    R8_UEP0_T_LEN = 0;
                    R8_UEP0_CTRL = UEP_R_RES_ACK | UEP_T_RES_NAK;
                    break;
                }
                break;

            case UIS_TOKEN_OUT:
                length = R8_USB_RX_LEN;
                if (g_usb_setup_code == USB_CDC_SET_LINE_CODING && length >= USB_CDC_LINE_CODING_SIZE) {
                    memcpy(g_usb_line_coding, pEP0_DataBuf, USB_CDC_LINE_CODING_SIZE);
                }
                break;

            case UIS_TOKEN_OUT | 2:
                if (R8_USB_INT_ST & RB_UIS_TOG_OK) {
                    length = R8_USB_RX_LEN;
                    usb_cdc_handle_ep2_out(length);
                }
                break;

            case UIS_TOKEN_IN | 1:
                R8_UEP1_CTRL = (R8_UEP1_CTRL & ~MASK_UEP_T_RES) | UEP_T_RES_NAK;
                break;

            case UIS_TOKEN_IN | 2:
                R8_UEP2_CTRL = (R8_UEP2_CTRL & ~MASK_UEP_T_RES) | UEP_T_RES_NAK;
                break;

            case UIS_TOKEN_OUT | 1:
            case UIS_TOKEN_IN | 3:
            case UIS_TOKEN_OUT | 3:
            case UIS_TOKEN_IN | 4:
            case UIS_TOKEN_OUT | 4:
                break;

            default:
                break;
            }
            R8_USB_INT_FG = RB_UIF_TRANSFER;
        }

        if (R8_USB_INT_ST & RB_UIS_SETUP_ACT) {
            PUSB_SETUP_REQ setup = pSetupReqPak;
            uint8_t request_type = setup->bRequestType;
            uint8_t request = setup->bRequest;

            R8_UEP0_CTRL = RB_UEP_R_TOG | RB_UEP_T_TOG | UEP_R_RES_ACK | UEP_T_RES_NAK;
            g_usb_setup_length = setup->wLength;
            g_usb_setup_code = request;
            errflag = 0;
            length = 0;

            if ((request_type & USB_REQ_TYP_MASK) == USB_REQ_TYP_STANDARD) {
                switch (request) {
                case USB_GET_DESCRIPTOR: {
                    uint8_t descriptor_type = (uint8_t)(setup->wValue >> 8);
                    uint8_t descriptor_index = (uint8_t)(setup->wValue & 0xFFu);

                    if (descriptor_type == USB_DESCR_TYP_DEVICE) {
                        g_usb_descriptor = g_usb_device_descriptor;
                        length = sizeof(g_usb_device_descriptor);
                    } else if (descriptor_type == USB_DESCR_TYP_CONFIG) {
                        g_usb_descriptor = g_usb_config_descriptor;
                        length = sizeof(g_usb_config_descriptor);
                    } else if (descriptor_type == USB_DESCR_TYP_STRING) {
                        if (descriptor_index == 0) {
                            g_usb_descriptor = g_usb_language_descriptor;
                            length = sizeof(g_usb_language_descriptor);
                        } else if (descriptor_index == 1) {
                            g_usb_descriptor = g_usb_manufacturer_descriptor;
                            length = sizeof(g_usb_manufacturer_descriptor);
                        } else if (descriptor_index == 2) {
                            g_usb_descriptor = g_usb_product_descriptor;
                            length = sizeof(g_usb_product_descriptor);
                        } else if (descriptor_index == 3) {
                            g_usb_descriptor = g_usb_serial_descriptor;
                            length = sizeof(g_usb_serial_descriptor);
                        } else {
                            errflag = 0xFF;
                        }
                    } else {
                        errflag = 0xFF;
                    }

                    if (!errflag) {
                        if (g_usb_setup_length > length) {
                            g_usb_setup_length = length;
                        }
                    }
                    break;
                }

                case USB_SET_ADDRESS:
                    g_usb_setup_length = (uint16_t)(setup->wValue & 0xFFu);
                    break;

                case USB_GET_CONFIGURATION:
                    pEP0_DataBuf[0] = g_usb_configuration;
                    g_usb_descriptor = pEP0_DataBuf;
                    g_usb_setup_length = 1;
                    length = 1;
                    break;

                case USB_SET_CONFIGURATION:
                    g_usb_configuration = (uint8_t)(setup->wValue & 0xFFu);
                    g_usb_ready = g_usb_configuration ? 1 : 0;
                    break;

                case USB_CLEAR_FEATURE:
                    if ((request_type & USB_REQ_RECIP_MASK) == USB_REQ_RECIP_ENDP) {
                        uint8_t endpoint = (uint8_t)(setup->wIndex & 0xFFu);
                        if (endpoint == 0x82u) {
                            R8_UEP2_CTRL = (R8_UEP2_CTRL & ~(RB_UEP_T_TOG | MASK_UEP_T_RES)) | UEP_T_RES_NAK;
                        } else if (endpoint == 0x02u) {
                            R8_UEP2_CTRL = (R8_UEP2_CTRL & ~(RB_UEP_R_TOG | MASK_UEP_R_RES)) | UEP_R_RES_ACK;
                        } else if (endpoint == 0x81u) {
                            R8_UEP1_CTRL = (R8_UEP1_CTRL & ~(RB_UEP_T_TOG | MASK_UEP_T_RES)) | UEP_T_RES_NAK;
                        } else {
                            errflag = 0xFF;
                        }
                    } else {
                        errflag = 0xFF;
                    }
                    break;

                case USB_GET_INTERFACE:
                    pEP0_DataBuf[0] = 0;
                    g_usb_descriptor = pEP0_DataBuf;
                    g_usb_setup_length = 1;
                    length = 1;
                    break;

                case USB_GET_STATUS:
                    pEP0_DataBuf[0] = 0;
                    pEP0_DataBuf[1] = 0;
                    g_usb_descriptor = pEP0_DataBuf;
                    g_usb_setup_length = 2;
                    length = 2;
                    break;

                default:
                    errflag = 0xFF;
                    break;
                }
            } else if ((request_type & USB_REQ_TYP_MASK) == 0x20u) {
                switch (request) {
                case USB_CDC_SET_LINE_CODING:
                    g_usb_descriptor = pEP0_DataBuf;
                    break;
                case USB_CDC_GET_LINE_CODING:
                    g_usb_descriptor = g_usb_line_coding;
                    g_usb_setup_length = USB_CDC_LINE_CODING_SIZE;
                    length = USB_CDC_LINE_CODING_SIZE;
                    g_usb_setup_code = USB_CDC_GET_LINE_CODING;
                    break;
                case USB_CDC_SET_CONTROL_LINE_STATE:
                    g_usb_dtr = (setup->wValue & 0x01u) ? 1 : 0;
                    g_usb_rts = (setup->wValue & 0x02u) ? 1 : 0;
                    break;
                case USB_CDC_SEND_BREAK:
                    break;
                default:
                    errflag = 0xFF;
                    break;
                }
            } else {
                errflag = 0xFF;
            }

            if (errflag) {
                R8_UEP0_CTRL = RB_UEP_R_TOG | RB_UEP_T_TOG |
                                UEP_R_RES_STALL | UEP_T_RES_STALL;
            } else {
                if (request_type & 0x80u) {
                    length = g_usb_setup_length >= USB_CDC_EP_SIZE
                                 ? USB_CDC_EP_SIZE
                                 : g_usb_setup_length;
                    if (length) {
                        memcpy(pEP0_DataBuf, g_usb_descriptor, length);
                        g_usb_descriptor += length;
                        g_usb_setup_length = (uint16_t)(g_usb_setup_length - length);
                    }
                } else {
                    length = 0;
                }

                R8_UEP0_T_LEN = length;
                R8_UEP0_CTRL = RB_UEP_R_TOG | RB_UEP_T_TOG |
                                UEP_R_RES_ACK | UEP_T_RES_ACK;
            }

            R8_USB_INT_FG = RB_UIF_TRANSFER;
        }
    } else if (intflag & RB_UIF_BUS_RST) {
        R8_USB_DEV_AD = 0;
        g_usb_configuration = 0;
        g_usb_ready = 0;
        R8_UEP0_CTRL = UEP_R_RES_ACK | UEP_T_RES_NAK;
        R8_UEP1_CTRL = UEP_R_RES_ACK | UEP_T_RES_NAK | RB_UEP_AUTO_TOG;
        R8_UEP2_CTRL = UEP_R_RES_ACK | UEP_T_RES_NAK | RB_UEP_AUTO_TOG;
        R8_UEP3_CTRL = UEP_R_RES_ACK | UEP_T_RES_NAK | RB_UEP_AUTO_TOG;
        R8_USB_INT_FG = RB_UIF_BUS_RST;
    } else if (intflag & RB_UIF_SUSPEND) {
        R8_USB_INT_FG = RB_UIF_SUSPEND;
    } else {
        R8_USB_INT_FG = intflag;
    }
}

__attribute__((interrupt("WCH-Interrupt-fast")))
__attribute__((section(".highcode")))
void USB_IRQHandler(void)
{
    USB_DevTransProcess();
}
