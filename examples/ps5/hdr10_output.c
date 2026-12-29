/* SPDX-License-Identifier: Apache-2.0
   Real HDR10 from a driver that only knows 8-bit pictures (docs/08-platform.md 8.8). For the console only: this file is here to be read and copied from.

   The Vulkan driver's swapchain registers its buffers with the console as 8-bit SDR ones. A 10-bit HDR10 buffer has the same four bytes a pixel in the same tiles. So nothing in the driver
   has to change: three of the console's functions get a wrapper at the link, and the wrapper names the same buffers BT.2020 / PQ.
       link with:  --wrap=sceVideoOutOpen --wrap=sceVideoOutSetBufferAttribute2 --wrap=sceVideoOutRegisterBuffers2
   Your swapchain images are then written as A2B10G10R10 with PQ-coded BT.2020 colours by your own last pass.

   The console takes HDR10 buffers only from a title whose sce_sys/param.json says so: "attribute" with bit 0x20000000 (536870912). It refuses otherwise, and also with a screen that
   does not do HDR. Then the same buffers are registered as SDR at once: there is always a picture. Changing it while running does not work (the driver keeps its buffers registered): next start.

   Where this was learned: the pixel format's code and the attribute from the hdr10 branch of PS5_Mesa, the display's answer from punktfunk's client-ps5. See CREDITS.md. */
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define PIXEL_FORMAT_HDR10 UINT64_C(0x8100070422000000)      /* 10:10:10:2, BT.2020 primaries, ST 2084 */
#define TITLE_SHOWS_HDR 0x20000000ul
#define DISPLAY_TAKES_HDR10 UINT64_C(0x80)                   /* in the first eight bytes of the capability answer */

int sceVideoOutGetDeviceCapabilityInfo_(int32_t handle, uint64_t *info, size_t size);
int __real_sceVideoOutOpen(int32_t user, int32_t bus, int32_t index, const void *parameter);
void __real_sceVideoOutSetBufferAttribute2(void *attribute, uint64_t format, uint32_t tiling, uint32_t width, uint32_t height, uint64_t r1, uint32_t r2, uint64_t r3);
int __real_sceVideoOutRegisterBuffers2(int32_t handle, int32_t set, int32_t start, void *buffers, int32_t count, void *attribute, int32_t r1, void *option);

static int32_t display = -1;
static int wanted, state;                                    /* state: 1 the console took HDR10 buffers, -1 it refused, 0 not tried */
static uint32_t last_tiling, last_width, last_height;

int __wrap_sceVideoOutOpen(int32_t user, int32_t bus, int32_t index, const void *parameter) {
    const int h = __real_sceVideoOutOpen(user, bus, index, parameter);
    if (h >= 0) display = h;
    return h;
}
void __wrap_sceVideoOutSetBufferAttribute2(void *attribute, uint64_t format, uint32_t tiling, uint32_t width, uint32_t height, uint64_t r1, uint32_t r2, uint64_t r3) {
    last_tiling = tiling, last_width = width, last_height = height;
    __real_sceVideoOutSetBufferAttribute2(attribute, wanted ? PIXEL_FORMAT_HDR10 : format, tiling, width, height, r1, r2, r3);
}
int __wrap_sceVideoOutRegisterBuffers2(int32_t handle, int32_t set, int32_t start, void *buffers, int32_t count, void *attribute, int32_t r1, void *option) {
    int r = __real_sceVideoOutRegisterBuffers2(handle, set, start, buffers, count, attribute, r1, option);
    if (!wanted) return r;
    state = r >= 0 ? 1 : -1;
    if (r < 0) {                                             /* (refused: the same buffers as SDR ones. The driver's own format code: write down what it passes on your build) */
        extern uint64_t driver_sdr_format;
        wanted = 0;
        __real_sceVideoOutSetBufferAttribute2(attribute, driver_sdr_format, last_tiling, last_width, last_height, 0, 0, 0);
        r = __real_sceVideoOutRegisterBuffers2(handle, set, start, buffers, count, attribute, r1, option);
    }
    return r;
}

/* before the swapchain is made. 0: HDR10 is asked for from here on. Else why not, for the menu and the log: 1 param.json does not say so, 2 the display or the console's setting does not take it */
int hdr10_ask(void) {
    char text[16384];
    FILE *f = fopen("/app0/sce_sys/param.json", "rb");
    const size_t n = f ? fread(text, 1, sizeof text - 1, f) : 0;
    if (f) fclose(f);
    text[n] = 0;
    const char *at = strstr(text, "\"attribute\"");
    at = at ? strchr(at, ':') : NULL;
    if (!at || !(strtoul(at + 1, NULL, 0) & TITLE_SHOWS_HDR)) return 1;
    uint64_t info = 0;
    if (display >= 0 && sceVideoOutGetDeviceCapabilityInfo_(display, &info, sizeof info) == 0 && !(info & DISPLAY_TAKES_HDR10)) return 2;
    wanted = 1;                                              /* (no answer: try, a refusal is caught above) */
    return 0;
}
int hdr10_active(void) { return state > 0; }                 /* (show this in the menu, not what was asked for) */
