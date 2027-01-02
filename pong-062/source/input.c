/*
 * Copyright (C) 2026 RadianceX
 *
 * SPDX-License-Identifier: 0BSD
 */

/**
 * @file
 * @brief CapSense buttons and slider, and the SW2 push button.
 */
#include <string.h>

#include "cybsp.h"
#include "cycfg_capsense.h"
#include "cyhal.h"

#include "board.h"

#define CAPSENSE_INTR_PRIORITY (7u) /**< Lowest. */

static volatile bool scan_complete; /**< Set by the interrupt. */
static uint32_t scans;              /**< Completed scans. */

/**
 * @brief CapSense hardware interrupt.
 */
static void capsense_isr(void)
{
    Cy_CapSense_InterruptHandler(CYBSP_CSD_HW, &cy_capsense_context);
}

/**
 * @brief All sensors were measured.
 */
static void end_of_scan(cy_stc_capsense_active_scan_sns_t *active_scan)
{
    (void)active_scan;
    scan_complete = true;
}

bool input_init(void)
{
    if ((CY_RSLT_SUCCESS !=
         cyhal_gpio_init(CYBSP_SW2, CYHAL_GPIO_DIR_INPUT, CYHAL_GPIO_DRIVE_PULLUP, true)) ||
        (CYRET_SUCCESS != Cy_CapSense_Init(&cy_capsense_context)) ||
        (CY_RSLT_SUCCESS !=
         cyhal_system_set_isr(CYBSP_CSD_IRQ, CYBSP_CSD_IRQ, CAPSENSE_INTR_PRIORITY, &capsense_isr)))
    {
        return false;
    }
    NVIC_ClearPendingIRQ(CYBSP_CSD_IRQ);
    NVIC_EnableIRQ(CYBSP_CSD_IRQ);
    return (CYRET_SUCCESS == Cy_CapSense_Enable(&cy_capsense_context)) &&
           (CYRET_SUCCESS == Cy_CapSense_RegisterCallback(CY_CAPSENSE_END_OF_SCAN_E, end_of_scan,
                                                          &cy_capsense_context)) &&
           (CYRET_SUCCESS == Cy_CapSense_ScanAllWidgets(&cy_capsense_context));
}

void input_poll(input_t *in)
{
    static input_t last;
    if (scan_complete)
    {
        scans++;
        (void)Cy_CapSense_ProcessAllWidgets(&cy_capsense_context);
        last.btn0 =
            Cy_CapSense_IsSensorActive(CY_CAPSENSE_BUTTON0_WDGT_ID, CY_CAPSENSE_BUTTON0_SNS0_ID,
                                       &cy_capsense_context) != 0u;
        last.btn1 =
            Cy_CapSense_IsSensorActive(CY_CAPSENSE_BUTTON1_WDGT_ID, CY_CAPSENSE_BUTTON1_SNS0_ID,
                                       &cy_capsense_context) != 0u;
        const cy_stc_capsense_touch_t *touch =
            Cy_CapSense_GetTouchInfo(CY_CAPSENSE_LINEARSLIDER0_WDGT_ID, &cy_capsense_context);
        last.slider_active =
            (touch != NULL) && (touch->numPosition != 0u) && (touch->ptrPosition != NULL);
        last.slider = last.slider_active ? touch->ptrPosition->x : 0u;

        /* Clear the flag before starting the scan: if a Bluetooth task preempts us in between,
         * the scan may finish first, and clearing afterwards would stop the input for good. */
        scan_complete = false;
        if (CYRET_SUCCESS != Cy_CapSense_ScanAllWidgets(&cy_capsense_context))
        {
            scan_complete = true; /* try again next frame */
        }
    }
    *in = last;
}

uint32_t input_scans(void)
{
    return scans;
}

bool input_sw2_pressed(void)
{
    static uint8_t held;
    if (cyhal_gpio_read(CYBSP_SW2))
    {
        held = 0u;
        return false;
    }
    if (held < 3u)
    {
        held++;
        return held == 3u; /* three frames of contact: debounced */
    }
    return false;
}
