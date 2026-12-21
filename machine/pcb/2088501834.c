#define MACHINE_CHIPSET RTL8372
#include "machine_defs.h"

__code const struct machine machine = {
	MACHINE_COMMON_SETTING,
	.mdi_cfg = MDI_CFG(MDI_SWAPPED, MDI_SWAPPED, MDI_STRAIGHT, MDI_STRAIGHT),
	.log_to_phys_port = {NOP, NOP, NOP, 5, 1, 2, 3, 4, 6},
	// The RTL8372N initialization already swaps the SDS0 8b/10b RX pair.
	.sds_settings[0] = EPHY_RTL8221B(1, GPIO_NA),
	.gpio_exp = {
		.addr = 0x21,
		.i2c = I2CBUS(GPIO49_I2C_SDA1, GPIO48_I2C_SCL1),
		.out = {0xe3, 0x02},
		.dir = {0x89, 0x02},
	},
	.sds_settings[1].usage = SDS_SFP,
	.sds_settings[1].sds_settings_t.sfp = {
		.pin_detect = GPIO_EXP(3),
		.pin_los = GPIO37,
		.pin_tx_disable = GPIO_EXP(1),
		.i2c = I2CBUS(GPIO47_I2C_SDA0, GPIO46_I2C_SCL0),
		.tx_disable_until_ready = true,
	},
	.reset_pin = GPIO_NA,
	.high_leds = { .enable = LED_27 },
	.port_led_set = {[MAC_SDS1] = 1},
	.led_sets = {
		{0, LEDS_2G5 | LEDS_TWO_PAIR_2G5 | LEDS_LINK | LEDS_ACT,
		 LEDS_1G | LEDS_100M | LEDS_10M | LEDS_LINK | LEDS_ACT, 0},
		{0, LEDS_10G | LEDS_LINK | LEDS_ACT,
		 LEDS_2G5 | LEDS_1G | LEDS_100M | LEDS_LINK | LEDS_ACT, 0},
	},
	.led_mux_custom = 1,
	.led_mux = {0x3f, 0x0d, 0x0e, 0x3f, 0x11, 0x12, 0x15, 0x3f,
		    0x16, 0x3f, 0x3f, 0x3f, 0x19, 0x3f, 0x3f, 0x1a,
		    0x3f, 0x3f, 0x1d, 0x3f, 0x3f, 0x1e, 0x3f, 0x3f,
		    0x3f, 0x3f, 0x21, 0x22},
};

MACHINE_CUSTOM_INIT(
	// Invert the SFP pair only. Enable the six pairs of port LED pads.
	reg_read_m(RTL837X_REG_LED_GLB_ACTIVE);
	sfr_mask_data(3, 0x0c, 0x0c);
	sfr_mask_data(2, 0x24, 0);
	sfr_mask_data(1, 0x91, 0);
	sfr_mask_data(0, 0x76, 0);
	reg_write_m(RTL837X_REG_LED_GLB_ACTIVE);

	reg_read_m(RTL837X_REG_LED_GLB_IO_EN);
	sfr_mask_data(0, 0x76, 0x76);
	reg_write_m(RTL837X_REG_LED_GLB_IO_EN);
)
