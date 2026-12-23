// DS Medic on the console - live pictures from the DSi's cameras.
// SPDX-License-Identifier: MIT
#include "ds.h"

#include <string.h>

#define CAM_NDMA 1
static uint16_t g_cam_buf[256 * 192] __attribute__((aligned(32)));
static bool g_cam_on, g_cam_busy;
static uint64_t g_cam_t0; // when the transfer that is running was started

// The camera interface only has room for a few lines of the picture. When the NDMA cannot fetch them in time (the
// screens' own DMA can hold the bus that long), it stops with an error, and the rest of the picture never comes.
static bool cam_stuck(void)
{
    return (REG_CAM_CNT & CAM_CNT_TRANSFER_ERROR) || dm_time_us() - g_cam_t0 > 1000000;
}

static void cam_end_transfer(void)
{
    REG_NDMA_CR(CAM_NDMA) = 0;
    cameraStopTransfer();
    g_cam_busy = false;
}

static void cam_wait(void)
{
    while (g_cam_busy && ndmaBusy(CAM_NDMA) && !cam_stuck())
        swiWaitForVBlank();
    cam_end_transfer();
}

bool plat_cam_init(void)
{
    if (!isDSiMode())
        return false;
    g_cam_on = cameraInit();
    g_cam_busy = false;
    return g_cam_on;
}

bool plat_cam_select(int which)
{
    if (!g_cam_on)
        return false;
    cam_wait();
    return cameraSelect(which ? CAMERA_OUTER : CAMERA_INNER);
}

bool plat_cam_poll(uint16_t *dst)
{
    if (!g_cam_on)
        return false;
    bool got = false;
    if (g_cam_busy && !ndmaBusy(CAM_NDMA))
    {
        cam_end_transfer();
        DC_InvalidateRange(g_cam_buf, sizeof(g_cam_buf));
        memcpy(dst, g_cam_buf, sizeof(g_cam_buf));
        got = true;
    }
    else if (g_cam_busy && cam_stuck())
        cam_end_transfer(); // this picture is lost, the next one is not
    if (!g_cam_busy)
    {
        g_cam_t0 = dm_time_us();
        DC_FlushRange(g_cam_buf, sizeof(g_cam_buf));
        DC_InvalidateRange(g_cam_buf, sizeof(g_cam_buf));
        g_cam_busy = cameraStartTransfer(g_cam_buf, MCUREG_APT_SEQ_CMD_PREVIEW, CAM_NDMA);
    }
    return got;
}

void plat_cam_stop(void)
{
    if (!g_cam_on)
        return;
    cam_wait();
    cameraDeinit();
    g_cam_on = false;
}
