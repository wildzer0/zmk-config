/*
 * Tocco a 1200 baud: se il Mac apre una porta CDC ACM a 1200 baud,
 * riavvia nel bootloader UF2 (GPREGRET = 0x57).
 * Controlla TUTTE le porte CDC ACM (registro e ZMK Studio).
 */
#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/devicetree.h>
#include <zephyr/drivers/uart.h>
#include <zephyr/sys/reboot.h>

#define UF2_MAGIC 0x57

#define CDC_DEV(node) DEVICE_DT_GET(node),

static const struct device *const cdc_devs[] = {
    DT_FOREACH_STATUS_OKAY(zephyr_cdc_acm_uart, CDC_DEV)
};

static void dfu_touch_fn(void *a, void *b, void *c) {
    while (true) {
        for (size_t i = 0; i < ARRAY_SIZE(cdc_devs); i++) {
            const struct device *dev = cdc_devs[i];
            uint32_t baud = 0;

            if (!device_is_ready(dev)) {
                continue;
            }
            if (uart_line_ctrl_get(dev, UART_LINE_CTRL_BAUD_RATE, &baud) == 0 && baud == 1200) {
                k_msleep(50);
                sys_reboot(UF2_MAGIC);
            }
        }
        k_msleep(200);
    }
}

/* Priorita' alta: deve funzionare anche se il thread del display occupa la CPU */
K_THREAD_DEFINE(kb40h_dfu_touch, 768, dfu_touch_fn, NULL, NULL, NULL,
                K_PRIO_PREEMPT(2), 0, 1500);
