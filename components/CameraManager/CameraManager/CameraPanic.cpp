// Only built with CONFIG_CAMERA_STATUS (see CMakeLists.txt).
// A panic ends in a restart, and "reset reason: panic" is all that is left of it. This keeps
// where it happened. The panic handler is wrapped at link time; the record lies in RTC
// memory, which a restart does not clear.
#include "CameraManager.hpp"

#include <cstring>
#include "esp_attr.h"
#include "esp_cpu_utils.h"
#include "esp_debug_helpers.h"
#include "esp_memory_utils.h"
#include "esp_private/panic_internal.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "xtensa_context.h"

extern "C" char* g_panic_abort_details;
extern "C" void __real_esp_panic_handler(panic_info_t* info);

namespace
{
constexpr uint32_t kMagic = 0x50414e43;  // "PANC"

struct PanicRecord
{
    uint32_t magic;
    uint32_t boots_since;
    PanicInfo info;
};

RTC_NOINIT_ATTR PanicRecord s_record;

void copyText(char* to, const size_t size, const char* from)
{
    size_t i = 0;
    for (; from && from[i] && i + 1 < size; ++i)
    {
        to[i] = from[i];
    }
    to[i] = '\0';
}
}  // namespace

extern "C" void __wrap_esp_panic_handler(panic_info_t* info)
{
    PanicInfo& out = s_record.info;
    s_record.magic = 0;  // not valid while it is being written
    s_record.boots_since = 0;
    out.core = static_cast<uint8_t>(info->core);
    // The handler below replaces the reason of an abort, so take it from the source.
    copyText(out.reason, sizeof(out.reason), g_panic_abort ? g_panic_abort_details : info->reason);
    const TaskHandle_t task = xTaskGetCurrentTaskHandleForCore(info->core);
    copyText(out.task, sizeof(out.task), task ? pcTaskGetName(task) : "");
    const auto* exc = static_cast<const XtExcFrame*>(info->frame);
    out.cause = static_cast<uint32_t>(exc->exccause);
    out.vaddr = static_cast<uint32_t>(exc->excvaddr);
    esp_backtrace_frame_t frame = {};
    frame.pc = static_cast<uint32_t>(exc->pc);
    frame.sp = static_cast<uint32_t>(exc->a1);
    frame.next_pc = static_cast<uint32_t>(exc->a0);
    frame.exc_frame = exc;
    out.depth = 0;
    out.backtrace[out.depth++] = esp_cpu_process_stack_pc(frame.pc);
    while (out.depth < kPanicBacktraceDepth && frame.next_pc != 0 && esp_stack_ptr_is_sane(frame.sp) && esp_backtrace_get_next_frame(&frame))
    {
        out.backtrace[out.depth++] = esp_cpu_process_stack_pc(frame.pc);
    }
    s_record.magic = kMagic;
    __real_esp_panic_handler(info);
}

void cameraPanicCountBoot()
{
    if (s_record.magic == kMagic)
    {
        ++s_record.boots_since;
    }
}

bool cameraLastPanic(PanicInfo& out)
{
    if (s_record.magic != kMagic || s_record.info.depth > kPanicBacktraceDepth)
    {
        return false;
    }
    out = s_record.info;
    out.reason[sizeof(out.reason) - 1] = '\0';
    out.task[sizeof(out.task) - 1] = '\0';
    out.boots_ago = s_record.boots_since ? s_record.boots_since - 1 : 0;
    return true;
}
