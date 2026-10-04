#pragma once

#ifdef __cplusplus
extern "C" {
#endif

// After a suspend event: resume at the first start-of-frame, in case the bus was never suspended.
void uvc_usb_watch_for_sof(void);

#ifdef __cplusplus
}
#endif
