#define MACHINE_CHIPSET RTL8372
#include "machine_defs.h"

/* Lianguo LG-SG13P-2.5G. The rear PoE input is panel port 4. */
#define PORT_LED (LEDS_2G5 | LEDS_TWO_PAIR_1G | LEDS_1G | LEDS_500M | \
		  LEDS_100M | LEDS_10M | LEDS_LINK | LEDS_ACT)

__code const struct machine machine = {
	MACHINE_COMMON_SETTING,
	.flash_sio = 1,
	.log_to_phys_port = {NOP, NOP, NOP, NOP, 1, 2, 3, 4, NOP},
	.sds_settings[0].usage = SDS_UNUSED,
	.sds_settings[1].usage = SDS_UNUSED,
	.reset_pin = GPIO_NA,
	.high_leds = { .mux = LED_27 | LED_29, .enable = LED_28_SYS | LED_29 },
	.port_led_set = {0},
	.led_sets = {{PORT_LED, PORT_LED, PORT_LED, PORT_LED}},
	/* LED10/15/21/25 select MACs 4/5/6/7. Park unused outputs on MAC8. */
	.led_mux_custom = 1,
	.led_mux = {
		0x20, 0x20, 0x20, 0x20, 0x20,
		0x20, 0x20, 0x20, 0x20, 0x20,
		0x10, 0x20, 0x20, 0x20, 0x20,
		0x14, 0x20, 0x20, 0x20, 0x20,
		0x20, 0x18, 0x20, 0x20, 0x20,
		0x1c, 0x20, 0x20,
	},
};

MACHINE_CUSTOM_INIT(
	reg_read_m(RTL837X_REG_LED_GLB_IO_EN);
	sfr_mask_data(1, 0, 0x84);
	sfr_mask_data(2, 0, 0x20);
	sfr_mask_data(3, 0, 0x02);
	reg_write_m(RTL837X_REG_LED_GLB_IO_EN);
)
