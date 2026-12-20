// USB Audio Class 1.0 device on top of ST's USB device core that ships with libDaisy.
// See usb_audio.h for the overview.
#include "usb_audio.h"

#include "stm32h7xx_hal.h"
#include "usbd_core.h"
#include "usbd_ctlreq.h"
#include "usbd_ioreq.h"

extern "C"
{
    extern USBD_HandleTypeDef hUsbDeviceFS;    // libDaisy hid/usb.cpp (also has the IRQ handlers)
    extern PCD_HandleTypeDef  hpcd_USB_OTG_FS; // libDaisy usbd/usbd_conf.c
}

namespace uac
{
Fifo<kOutCh, kFifoFrames> out_fifo;
Fifo<kInCh, kFifoFrames>  in_fifo;
void (*sof_hook)(uint32_t) = nullptr;

namespace
{
// ---- identity -------------------------------------------------------------------------------------------------
// 0x0483 = STMicroelectronics, 0x5730 = their "STM32 Audio" example PID. Fine for a lab device; get your own
// (e.g. pid.codes) before shipping anything. Don't reuse libDaisy's CDC PID (0x5740): Windows caches per VID/PID.
constexpr uint16_t kVid = 0x0483;
constexpr uint16_t kPid = 0x5730;
constexpr uint16_t kBcdDevice = 0x0100;
constexpr char     kDescRev   = 'b'; // in the serial number; bump when the descriptors change

constexpr uint8_t kEpOut = 0x01;
constexpr uint8_t kEpIn  = 0x81;

constexpr uint8_t kItfControl = 0, kItfOut = 1, kItfIn = 2;

// ---- descriptors ----------------------------------------------------------------------------------------------
#define LO(x) (uint8_t)((x)&0xFF)
#define HI(x) (uint8_t)(((x) >> 8) & 0xFF)

constexpr uint16_t ChannelConfig(uint32_t ch)
{
    // Predefined speaker positions so Windows picks a sane layout; others: "no spatial info".
    return ch == 1   ? 0x0000
           : ch == 2 ? 0x0003  // L R
           : ch == 4 ? 0x0033  // quad: L R BL BR
           : ch == 6 ? 0x003F  // 5.1
           : ch == 8 ? 0x063F  // 7.1
                     : 0x0000;
}

alignas(4) uint8_t device_desc[USB_LEN_DEV_DESC] = {
    USB_LEN_DEV_DESC, USB_DESC_TYPE_DEVICE,
    0x00, 0x02,       // bcdUSB 2.00
    0x00, 0x00, 0x00, // class defined per interface
    USB_MAX_EP0_SIZE, // 64
    LO(kVid), HI(kVid), LO(kPid), HI(kPid), LO(kBcdDevice), HI(kBcdDevice),
    USBD_IDX_MFC_STR, USBD_IDX_PRODUCT_STR, USBD_IDX_SERIAL_STR,
    1, // configurations
};

constexpr uint16_t kAcLen    = 10 + 12 + 9 + 12 + 9; // header + IT1 + OT2 + IT3 + OT4
constexpr uint16_t kAsLen    = 9 + 9 + 7 + 11 + 9 + 7;
constexpr uint16_t kTotalLen = 9 + 9 + kAcLen + 2 * kAsLen;

alignas(4) uint8_t config_desc[] = {
    // Configuration
    9, USB_DESC_TYPE_CONFIGURATION, LO(kTotalLen), HI(kTotalLen),
    3,    // interfaces
    1,    // bConfigurationValue
    0,    // iConfiguration
    0x80, // bus powered
    250,  // 500 mA

    // Interface 0: AudioControl
    9, USB_DESC_TYPE_INTERFACE, kItfControl, 0, 0, 0x01 /*audio*/, 0x01 /*control*/, 0x00, 0,
    // CS AC header
    10, 0x24, 0x01, 0x00, 0x01 /*bcdADC 1.00*/, LO(kAcLen), HI(kAcLen), 2 /*streaming itfs*/, kItfOut, kItfIn,
    // IT 1: USB streaming (from host)
    12, 0x24, 0x02, 1, 0x01, 0x01, 0, (uint8_t)kOutCh, LO(ChannelConfig(kOutCh)), HI(ChannelConfig(kOutCh)), 0, 0,
    // OT 2: speaker, source IT 1
    9, 0x24, 0x03, 2, 0x01, 0x03, 0, 1, 0,
    // IT 3: line input (not "microphone": Windows runs mic processing on multichannel mics and its shared-mode
    // capture then returned only silence), no spatial channel layout
    12, 0x24, 0x02, 3, 0x03, 0x06, 0, (uint8_t)kInCh, 0x00, 0x00, 0, 0,
    // OT 4: USB streaming (to host), source IT 3
    9, 0x24, 0x03, 4, 0x01, 0x01, 0, 3, 0,

    // Interface 1 alt 0: playback, zero bandwidth
    9, USB_DESC_TYPE_INTERFACE, kItfOut, 0, 0, 0x01, 0x02 /*streaming*/, 0x00, 0,
    // Interface 1 alt 1: playback
    9, USB_DESC_TYPE_INTERFACE, kItfOut, 1, 1, 0x01, 0x02, 0x00, 0,
    7, 0x24, 0x01, 1 /*terminal link IT 1*/, 1 /*delay*/, 0x01, 0x00 /*PCM*/,
    11, 0x24, 0x02, 0x01 /*type I*/, (uint8_t)kOutCh, 2 /*bytes*/, 16 /*bits*/, 1, LO(kSampleRate), HI(kSampleRate), (uint8_t)(kSampleRate >> 16),
    9, USB_DESC_TYPE_ENDPOINT, kEpOut, 0x0D /*iso, synchronous*/, LO(kOutPacket), HI(kOutPacket), 1, 0, 0,
    7, 0x25, 0x01, 0x00, 0x00, 0x00, 0x00,

    // Interface 2 alt 0: record, zero bandwidth
    9, USB_DESC_TYPE_INTERFACE, kItfIn, 0, 0, 0x01, 0x02, 0x00, 0,
    // Interface 2 alt 1: record
    9, USB_DESC_TYPE_INTERFACE, kItfIn, 1, 1, 0x01, 0x02, 0x00, 0,
    7, 0x24, 0x01, 4 /*terminal link OT 4*/, 1, 0x01, 0x00,
    11, 0x24, 0x02, 0x01, (uint8_t)kInCh, 2, 16, 1, LO(kSampleRate), HI(kSampleRate), (uint8_t)(kSampleRate >> 16),
    9, USB_DESC_TYPE_ENDPOINT, kEpIn, 0x0D, LO(kInPacket), HI(kInPacket), 1, 0, 0,
    7, 0x25, 0x01, 0x00, 0x00, 0x00, 0x00,
};
static_assert(sizeof(config_desc) == kTotalLen, "config descriptor length mismatch");

alignas(4) uint8_t qualifier_desc[10] = {10, USB_DESC_TYPE_DEVICE_QUALIFIER, 0x00, 0x02, 0, 0, 0, 0x40, 1, 0};
alignas(4) uint8_t langid_desc[4]     = {4, USB_DESC_TYPE_STRING, 0x09, 0x04};
alignas(4) uint8_t str_buf[USBD_MAX_STR_DESC_SIZ];

char serial[21]; // 12 hex digits from the chip's unique ID, so several units can be told apart + "-<out>x<in>"
const char *serial_ptr = serial; // replaced by the debug report

uint8_t *StrDesc(const char *s, uint16_t *len)
{
    USBD_GetString((uint8_t *)s, str_buf, len);
    return str_buf;
}

uint8_t *GetDeviceDesc(USBD_SpeedTypeDef, uint16_t *len)
{
    *len = sizeof(device_desc);
    return device_desc;
}
uint8_t *GetLangIdDesc(USBD_SpeedTypeDef, uint16_t *len)
{
    *len = sizeof(langid_desc);
    return langid_desc;
}
uint8_t *GetMfcDesc(USBD_SpeedTypeDef, uint16_t *len) { return StrDesc("Electro-Smith / PlanPlan", len); }
uint8_t *GetProductDesc(USBD_SpeedTypeDef, uint16_t *len) { return StrDesc("DXC Mother USB Audio", len); }
uint8_t *GetSerialDesc(USBD_SpeedTypeDef, uint16_t *len) { return StrDesc(serial_ptr, len); }
uint8_t *GetConfigDescStr(USBD_SpeedTypeDef, uint16_t *len) { return StrDesc("Audio", len); }
uint8_t *GetInterfaceDescStr(USBD_SpeedTypeDef, uint16_t *len) { return StrDesc("Audio", len); }

USBD_DescriptorsTypeDef desc_cb = {
    GetDeviceDesc, GetLangIdDesc, GetMfcDesc, GetProductDesc, GetSerialDesc, GetConfigDescStr, GetInterfaceDescStr,
#if(USBD_LPM_ENABLED == 1)
    nullptr,
#endif
};

// ---- state ----------------------------------------------------------------------------------------------------
volatile uint8_t alt_out = 0, alt_in = 0;
alignas(4) uint8_t out_pkt[kOutPacket + 4];
alignas(4) int16_t in_pkt[kFramesPerMs * kInCh];
alignas(4) uint8_t ctrl_buf[8];
uint32_t           in_idle = 0; // SOFs since the IN endpoint was last armed
volatile uint32_t  in_stalls = 0; // times a stuck IN packet was flushed

// Register access for EP1 of USB_OTG_FS (the HAL macros need a local USBx_BASE).
constexpr uint32_t kBase = USB_OTG_FS_PERIPH_BASE;
inline USB_OTG_DeviceTypeDef *Dev() { return (USB_OTG_DeviceTypeDef *)(kBase + USB_OTG_DEVICE_BASE); }
inline USB_OTG_INEndpointTypeDef *InEp1()
{
    return (USB_OTG_INEndpointTypeDef *)(kBase + USB_OTG_IN_ENDPOINT_BASE + 1 * USB_OTG_EP_REG_SIZE);
}

// ---- debug counters (reported via the serial number, see DebugReenumerate) ----
volatile uint32_t dbg_send = 0, dbg_datain = 0, dbg_altin = 0, dbg_sof = 0, dbg_fail = 0, dbg_fail_idx = 0;
volatile uint32_t dbg_regs[5];
volatile bool     debug_req = false;
uint32_t          debug_run = 0;

void SendIn(USBD_HandleTypeDef *pdev)
{
    dbg_send++;
    in_fifo.Read(in_pkt, kFramesPerMs, kFifoTarget, kFifoHigh);
    USBD_LL_Transmit(pdev, kEpIn, (uint8_t *)in_pkt, kInPacket);
    in_idle = 0;
}

// Disable EP1 IN (if enabled) and flush its TX FIFO.
void StopIn()
{
    USB_OTG_INEndpointTypeDef *ep = InEp1();
    if(ep->DIEPCTL & USB_OTG_DIEPCTL_EPENA)
    {
        ep->DIEPCTL |= USB_OTG_DIEPCTL_SNAK;
        for(int i = 0; i < 2000 && !(ep->DIEPINT & USB_OTG_DIEPINT_INEPNE); i++) {}
        ep->DIEPCTL |= USB_OTG_DIEPCTL_EPDIS | USB_OTG_DIEPCTL_SNAK;
        for(int i = 0; i < 2000 && !(ep->DIEPINT & USB_OTG_DIEPINT_EPDISD); i++) {}
        ep->DIEPINT = USB_OTG_DIEPINT_EPDISD | USB_OTG_DIEPINT_INEPNE;
    }
    USB_FlushTxFifo(USB_OTG_FS, 1);
    in_stalls++;
}

// Development aid: 50 consecutive packets with kMagic1/kMagic2 on playback channels 1+2 (bit-exact, so WASAPI
// exclusive mode) = reboot into the STM32 DFU bootloader, no BOOT button needed. See tools/dfu_reset.py.
volatile bool bootloader_req = false;
uint32_t      magic_run      = 0;
void CheckMagic(const int16_t *p, uint32_t frames)
{
    bool ok = frames == kFramesPerMs;
    for(uint32_t i = 0; ok && i < frames; i++)
        ok = p[i * kOutCh] == kMagic1 && (kOutCh < 2 || p[i * kOutCh + 1] == kMagic2);
    magic_run = ok ? magic_run + 1 : 0;
    if(magic_run >= 50)
        bootloader_req = true;
    bool dbg = frames == kFramesPerMs && kOutCh >= 2;
    for(uint32_t i = 0; dbg && i < frames; i++)
        dbg = p[i * kOutCh] == kMagic1 && p[i * kOutCh + 1] == kMagicDebug;
    debug_run = dbg ? debug_run + 1 : 0;
    if(debug_run == 50)
    {
        USB_OTG_INEndpointTypeDef *ep = InEp1();
        dbg_regs[0] = ep->DIEPCTL;
        dbg_regs[1] = ep->DIEPINT;
        dbg_regs[2] = ep->DIEPTSIZ;
        dbg_regs[3] = ep->DTXFSTS;
        dbg_regs[4] = USB_OTG_FS->GINTSTS;
        debug_req = true;
    }
}

void SetAltOut(USBD_HandleTypeDef *pdev, uint8_t alt)
{
    if(alt_out)
    {
        USBD_LL_FlushEP(pdev, kEpOut);
        USBD_LL_CloseEP(pdev, kEpOut);
        pdev->ep_out[kEpOut & 0xF].is_used = 0;
    }
    alt_out = alt;
    if(alt)
    {
        USBD_LL_OpenEP(pdev, kEpOut, USBD_EP_TYPE_ISOC, kOutPacket);
        pdev->ep_out[kEpOut & 0xF].is_used = 1;
        USBD_LL_PrepareReceive(pdev, kEpOut, out_pkt, kOutPacket);
    }
}

void SetAltIn(USBD_HandleTypeDef *pdev, uint8_t alt)
{
    if(alt_in)
    {
        USBD_LL_FlushEP(pdev, kEpIn);
        USBD_LL_CloseEP(pdev, kEpIn);
        pdev->ep_in[kEpIn & 0xF].is_used = 0;
    }
    alt_in = alt;
    if(alt)
    {
        dbg_altin++;
        USBD_LL_OpenEP(pdev, kEpIn, USBD_EP_TYPE_ISOC, kInPacket);
        pdev->ep_in[kEpIn & 0xF].is_used = 1;
        USBD_LL_FlushEP(pdev, kEpIn);
        in_fifo.Recenter(kFifoTarget);
        SendIn(pdev);
    }
}

// ---- class callbacks ------------------------------------------------------------------------------------------
uint8_t ClassInit(USBD_HandleTypeDef *, uint8_t)
{
    alt_out = alt_in = 0;
    return USBD_OK;
}

uint8_t ClassDeInit(USBD_HandleTypeDef *pdev, uint8_t)
{
    SetAltOut(pdev, 0);
    SetAltIn(pdev, 0);
    return USBD_OK;
}

uint8_t ClassSetupImpl(USBD_HandleTypeDef *pdev, USBD_SetupReqTypedef *req);
uint8_t ClassSetup(USBD_HandleTypeDef *pdev, USBD_SetupReqTypedef *req)
{
    uint8_t r = ClassSetupImpl(pdev, req);
    if(r != USBD_OK)
    {
        dbg_fail     = ((uint32_t)req->bmRequest << 24) | ((uint32_t)req->bRequest << 16) | req->wValue;
        dbg_fail_idx = req->wIndex;
    }
    return r;
}

uint8_t ClassSetupImpl(USBD_HandleTypeDef *pdev, USBD_SetupReqTypedef *req)
{
    const uint8_t recipient = req->bmRequest & 0x1F; // 1 = interface, 2 = endpoint
    switch(req->bmRequest & USB_REQ_TYPE_MASK)
    {
        case USB_REQ_TYPE_CLASS:
            if(req->bRequest == 0x01) // SET_CUR (e.g. sampling frequency): accept and ignore
            {
                if(req->wLength)
                    USBD_CtlPrepareRx(pdev, ctrl_buf, req->wLength < sizeof(ctrl_buf) ? req->wLength : sizeof(ctrl_buf));
                else if(recipient == 2)
                    USBD_CtlSendStatus(pdev); // the core only sends this for interface requests
                return USBD_OK;
            }
            if((req->bRequest & 0x80) && recipient == 2 && HI(req->wValue) == 0x01) // GET_xxx SAMPLING_FREQ
            {
                ctrl_buf[0] = LO(kSampleRate);
                ctrl_buf[1] = HI(kSampleRate);
                ctrl_buf[2] = (uint8_t)(kSampleRate >> 16);
                USBD_CtlSendData(pdev, ctrl_buf, req->wLength < 3 ? req->wLength : 3);
                return USBD_OK;
            }
            USBD_CtlError(pdev, req);
            return USBD_FAIL;

        case USB_REQ_TYPE_STANDARD:
            switch(req->bRequest)
            {
                case USB_REQ_GET_STATUS:
                    ctrl_buf[0] = ctrl_buf[1] = 0;
                    USBD_CtlSendData(pdev, ctrl_buf, 2);
                    return USBD_OK;
                case USB_REQ_GET_INTERFACE:
                    ctrl_buf[0] = LO(req->wIndex) == kItfOut ? alt_out : LO(req->wIndex) == kItfIn ? alt_in : 0;
                    USBD_CtlSendData(pdev, ctrl_buf, 1);
                    return USBD_OK;
                case USB_REQ_SET_INTERFACE:
                {
                    uint8_t itf = LO(req->wIndex), alt = LO(req->wValue);
                    if(pdev->dev_state == USBD_STATE_CONFIGURED && alt <= 1)
                    {
                        if(itf == kItfOut)
                            SetAltOut(pdev, alt);
                        else if(itf == kItfIn)
                            SetAltIn(pdev, alt);
                        else if(alt != 0)
                            break;
                        return USBD_OK;
                    }
                    break;
                }
                case USB_REQ_CLEAR_FEATURE: return USBD_OK;
                default: break;
            }
            USBD_CtlError(pdev, req);
            return USBD_FAIL;

        default: USBD_CtlError(pdev, req); return USBD_FAIL;
    }
}

uint8_t ClassEP0RxReady(USBD_HandleTypeDef *) { return USBD_OK; }

uint8_t ClassDataIn(USBD_HandleTypeDef *pdev, uint8_t epnum)
{
    dbg_datain++;
    if(epnum == (kEpIn & 0x7F) && alt_in)
        SendIn(pdev); // goes out in the next frame
    return USBD_OK;
}

uint8_t ClassDataOut(USBD_HandleTypeDef *pdev, uint8_t epnum)
{
    if(epnum == kEpOut && alt_out)
    {
        uint32_t n = USBD_LL_GetRxDataSize(pdev, epnum) / (kOutCh * 2);
        CheckMagic((const int16_t *)out_pkt, n);
        out_fifo.Write((const int16_t *)out_pkt, n);
        USBD_LL_PrepareReceive(pdev, kEpOut, out_pkt, kOutPacket);
    }
    return USBD_OK;
}

uint8_t ClassSOF(USBD_HandleTypeDef *pdev)
{
    uint32_t fn = (Dev()->DSTS & USB_OTG_DSTS_FNSOF) >> USB_OTG_DSTS_FNSOF_Pos;
    if(sof_hook)
        sof_hook(fn & 0x7FF);
    dbg_sof++;

    // A packet is armed in frame N for frame N+1 (DataIn). If the host didn't fetch it in N+1 (e.g. the
    // first packet after SET_INTERFACE, before the host starts polling), the OTG core keeps it stuck in
    // the FIFO; ST's core doesn't forward "incomplete ISO IN". So at the SOF of N+2: disable the endpoint,
    // flush its FIFO and arm a fresh packet (for N+3).
    if(alt_in && ++in_idle >= 2)
    {
        StopIn();
        SendIn(pdev);
    }
    return USBD_OK;
}

uint8_t ClassIsoInIncomplete(USBD_HandleTypeDef *, uint8_t) { return USBD_OK; }
uint8_t ClassIsoOutIncomplete(USBD_HandleTypeDef *, uint8_t) { return USBD_OK; }

uint8_t *GetCfgDesc(uint16_t *len)
{
    *len = sizeof(config_desc);
    return config_desc;
}
uint8_t *GetQualifierDesc(uint16_t *len)
{
    *len = sizeof(qualifier_desc);
    return qualifier_desc;
}

#if(USBD_SUPPORT_USER_STRING == 1U)
uint8_t *GetUsrStr(USBD_HandleTypeDef *pdev, uint8_t, uint16_t *len)
{
    // e.g. Windows' 0xEE "MS OS descriptor" probe: we have none -> stall (the core would otherwise just hang).
    USBD_LL_StallEP(pdev, 0x80);
    USBD_LL_StallEP(pdev, 0x00);
    *len = 0;
    return nullptr;
}
#endif

USBD_ClassTypeDef audio_class = {
    ClassInit,    ClassDeInit,          ClassSetup,
    nullptr,      ClassEP0RxReady,      ClassDataIn,
    ClassDataOut, ClassSOF,             ClassIsoInIncomplete,
    ClassIsoOutIncomplete,
    GetCfgDesc,   GetCfgDesc,           GetCfgDesc,
    GetQualifierDesc,
#if(USBD_SUPPORT_USER_STRING == 1U)
    GetUsrStr,
#endif
};

void MakeSerial()
{
    const volatile uint32_t *uid = (const volatile uint32_t *)UID_BASE;
    uint32_t id = uid[0] ^ uid[2];
    uint32_t id2 = uid[1];
    const char *hex = "0123456789ABCDEF";
    for(int i = 0; i < 8; i++)
        serial[i] = hex[(id >> (28 - 4 * i)) & 0xF];
    for(int i = 0; i < 4; i++)
        serial[8 + i] = hex[(id2 >> (12 - 4 * i)) & 0xF];
    // channel config in the serial: Windows caches endpoints per serial, so a new layout gets a fresh device
    serial[12] = '-';
    serial[13] = (char)('0' + kOutCh / 10);
    serial[14] = (char)('0' + kOutCh % 10);
    serial[15] = 'x';
    serial[16] = (char)('0' + kInCh / 10);
    serial[17] = (char)('0' + kInCh % 10);
    serial[18] = kDescRev; // bump when the descriptors change (same reason)
    serial[19] = 0;
}

} // namespace

bool OutStreaming() { return alt_out != 0; }
bool InStreaming() { return alt_in != 0; }
bool BootloaderRequested() { return bootloader_req; }
bool DebugRequested() { return debug_req; }

void DebugReenumerate()
{
    // Serial = "D" + hex fields: send-datain-altin-stalls-sof-DIEPCTL-DIEPINT-DIEPTSIZ-DTXFSTS-GINTSTS-fail-failidx
    static char s[120];
    const uint32_t v[] = {dbg_send, dbg_datain, dbg_altin, in_stalls, dbg_sof, dbg_regs[0], dbg_regs[1],
                          dbg_regs[2], dbg_regs[3], dbg_regs[4], dbg_fail, dbg_fail_idx};
    const char *hex = "0123456789ABCDEF";
    char *q = s;
    *q++ = 'D';
    for(uint32_t k = 0; k < sizeof(v) / sizeof(v[0]); k++)
    {
        *q++ = '-';
        for(int i = 7; i >= 0; i--)
            *q++ = hex[(v[k] >> (4 * i)) & 0xF];
    }
    *q = 0;
    serial_ptr = s;
    debug_req  = false;
    debug_run  = 0;
    USBD_Stop(&hUsbDeviceFS);
    HAL_Delay(500);
    USBD_Start(&hUsbDeviceFS);
}

void Init()
{
    MakeSerial();
    USBD_Init(&hUsbDeviceFS, &desc_cb, DEVICE_FS);
    USBD_RegisterClass(&hUsbDeviceFS, &audio_class);

    // libDaisy's USBD_LL_Init sizes the FIFOs for CDC. OTG_FS has 4 KB (1024 words):
    // RX 512 words (incl. a 576+ byte iso OUT packet), EP0 TX 64, EP1 TX 256 (one iso IN packet).
    HAL_PCDEx_SetRxFiFo(&hpcd_USB_OTG_FS, 0x200);
    HAL_PCDEx_SetTxFiFo(&hpcd_USB_OTG_FS, 0, 0x40);
    HAL_PCDEx_SetTxFiFo(&hpcd_USB_OTG_FS, 1, 0x100);

    // SOF interrupt (libDaisy leaves it off): drives the clock lock.
    hpcd_USB_OTG_FS.Init.Sof_enable = ENABLE;
    USB_OTG_FS->GINTMSK |= USB_OTG_GINTMSK_SOFM;

    USBD_Start(&hUsbDeviceFS);
}

} // namespace uac
