/*
 * Guards around the dwc2 device driver of TinyUSB 0.15, which is a managed component and
 * is therefore wrapped at link time (see CMakeLists.txt) instead of being patched.
 *
 * 1. Lost register updates. The driver changes registers shared by all endpoints
 *    (DIEPEMPMSK, GINTMSK) by read-modify-write, in the interrupt and in whichever task
 *    starts a transfer. On two cores both run at the same time. A lost update of
 *    DIEPEMPMSK leaves an IN endpoint enabled with its FIFO-empty interrupt masked: the
 *    endpoint never sends again and the stack keeps it busy for good. One spinlock around
 *    the interrupt handler and around the start of a transfer closes this.
 *
 * 2. Suspend without resume. The controller reports a suspend after 3 ms without bus
 *    activity. If the bus then simply goes on, no resume follows and the stack stays
 *    "suspended". uvc_usb_watch_for_sof() arms the driver's one-shot SOF interrupt: the
 *    first start-of-frame proves a running bus and the stack resumes by itself.
 */
#include "freertos/FreeRTOS.h"
#include "esp_intr_alloc.h"
#include "soc/interrupts.h"
#include "tusb.h"
#include "device/dcd.h"
#include "portable/synopsys/dwc2/dwc2_type.h"
#include "usb_dcd_guard.h"

#define USB_OTG_REGS ((dwc2_regs_t *)0x60080000UL)  // as DWC2_FS_PERIPH_BASE in tinyusb's dwc2_esp32.h

static portMUX_TYPE s_dcd_lock = portMUX_INITIALIZER_UNLOCKED;
static intr_handle_t s_usb_intr;

bool __real_dcd_edpt_xfer(uint8_t rhport, uint8_t ep_addr, uint8_t *buffer, uint16_t total_bytes);
bool __real_dcd_edpt_xfer_fifo(uint8_t rhport, uint8_t ep_addr, tu_fifo_t *ff, uint16_t total_bytes);

static void usb_isr(void *arg)
{
    (void)arg;
    portENTER_CRITICAL_ISR(&s_dcd_lock);
    dcd_int_handler(0);
    portEXIT_CRITICAL_ISR(&s_dcd_lock);
}

// Replaces the driver's own registration, so that its handler runs under the lock.
void __wrap_dcd_int_enable(uint8_t rhport)
{
    (void)rhport;
    if (!s_usb_intr)
    {
        esp_intr_alloc(ETS_USB_INTR_SOURCE, ESP_INTR_FLAG_LOWMED, usb_isr, NULL, &s_usb_intr);
    }
}

void __wrap_dcd_int_disable(uint8_t rhport)
{
    (void)rhport;
    if (s_usb_intr)
    {
        esp_intr_free(s_usb_intr);
        s_usb_intr = NULL;
    }
}

bool __wrap_dcd_edpt_xfer(uint8_t rhport, uint8_t ep_addr, uint8_t *buffer, uint16_t total_bytes)
{
    portENTER_CRITICAL(&s_dcd_lock);
    const bool ok = __real_dcd_edpt_xfer(rhport, ep_addr, buffer, total_bytes);
    portEXIT_CRITICAL(&s_dcd_lock);
    return ok;
}

bool __wrap_dcd_edpt_xfer_fifo(uint8_t rhport, uint8_t ep_addr, tu_fifo_t *ff, uint16_t total_bytes)
{
    portENTER_CRITICAL(&s_dcd_lock);
    const bool ok = __real_dcd_edpt_xfer_fifo(rhport, ep_addr, ff, total_bytes);
    portEXIT_CRITICAL(&s_dcd_lock);
    return ok;
}

void uvc_usb_watch_for_sof(void)
{
    dwc2_regs_t *dwc2 = USB_OTG_REGS;
    // The driver's interrupt masks SOF again at the first one and reports the bus as resumed.
    portENTER_CRITICAL(&s_dcd_lock);
    dwc2->gintsts = GINTSTS_SOF;
    dwc2->gintmsk |= GINTMSK_SOFM;
    portEXIT_CRITICAL(&s_dcd_lock);
}
