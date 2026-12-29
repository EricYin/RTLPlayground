#define MACHINE_CHIPSET RTL8373
#include "machine_defs.h"
#ifdef POE_IP808AR
#include "poe.h"

__code const struct ip808ar_config ip808ar = {
	.i2c = I2CBUS(GPIO49_I2C_SDA1, GPIO48_I2C_SCL1),
	.addr = 0x74,
	.hold = GPIO38,
	.pulse = GPIO30_ACL_BIT3_EN,
	.led = GPIO_EXP(0),
	.max_led = GPIO_EXP(12),
	.budget_w = 116,
	.master_ctrl = 0x3cf, // Factory I2C master setting for the isolated PSE bus.
};
#endif

// Mercury SE109P Pro, based on coolsnowwolf/RTLPlayground #45.
__code const struct machine machine = {
	MACHINE_COMMON_SETTING,
	.log_to_phys_port = {1, 2, 3, 4, 5, 6, 7, 8, 9},
	.mdi_cfg = MDI_CFG_KEEP_RESET,
	.rtl8224_mdi_cfg = MDI_CFG_KEEP_RESET,
	.sds_flags = {SDS_SKIP_N_POLARITY, SDS_SKIP_N_POLARITY},
	.sds_settings[0] = EPHY_RTL8224(GPIO36_PWM_OUT),
	.sds_settings[1].usage = SDS_SFP,
	.sds_settings[1].sds_settings_t.sfp = {
		.pin_detect = GPIO37,
		.pin_los = GPIO_NA,
		.pin_tx_disable = GPIO_NA,
		.i2c = I2CBUS(GPIO47_I2C_SDA0, GPIO46_I2C_SCL0),
	},
	.gpio_exp = {
		.addr = 0x20,
		.i2c = I2CBUS(GPIO41_I2C_SDA3_MDIO1, GPIO40_I2C_SCL3_MDC1),
		.out = {0x00, 0xe1},
		.dir = {0x00, 0x43},
	},
	.reset_pin = GPIO_EXP(9),
	.high_leds = { .mux = LED_28_SYS | LED_29, .enable = LED_27 | LED_28_SYS },
	.port_led_set = {[MAC_SDS1] = 1},
	.led_sets = {
		{
			LEDS_2G5 | LEDS_LINK | LEDS_ACT,
			LEDS_1G | LEDS_100M | LEDS_10M | LEDS_LINK | LEDS_ACT,
			0, 0,
		}, {
			LEDS_10G | LEDS_LINK | LEDS_ACT,
			LEDS_2G5 | LEDS_1G | LEDS_100M | LEDS_10M | LEDS_LINK | LEDS_ACT,
			0, 0,
		},
	},
	.led_mux_custom = 1,
	.led_mux = {
		0x00, 0x01, 0x04, 0x05, 0x08, 0x09, 0x0c, 0x3f, 0x0d, 0x10,
		0x11, 0x3f, 0x14, 0x3f, 0x3f, 0x15, 0x3f, 0x3f, 0x18, 0x3f,
		0x3f, 0x19, 0x3f, 0x3f, 0x1c, 0x1d, 0x20, 0x21,
	},
};

MACHINE_CUSTOM_INIT(
	// Drive the active-low board reset high before enabling its output.
	reg_bit_set(RTL837X_REG_GPIO_32_63_OUTPUT, GPIO39_I2C_SDA4 - 32);
	reg_bit_set(RTL837X_REG_GPIO_32_63_DIRECTION, GPIO39_I2C_SDA4 - 32);
	reg_bit_set(RTL837X_PIN_MUX_1, 29);

	// Only pads 0–3 and 26–27 are active high.
	reg_read_m(RTL837X_REG_LED_GLB_ACTIVE);
	sfr_mask_data(0, 0x7f, 0x0f);
	sfr_mask_data(1, 0x97, 0);
	sfr_mask_data(2, 0x24, 0);
	sfr_mask_data(3, 0x0f, 0x0c);
	reg_write_m(RTL837X_REG_LED_GLB_ACTIVE);

	reg_read_m(RTL837X_REG_LED_GLB_IO_EN);
	sfr_mask_data(0, 0x7f, 0x7f);
	sfr_mask_data(1, 0x97, 0x97);
	sfr_mask_data(2, 0x24, 0x24);
	sfr_mask_data(3, 0x0f, 0x0f);
	reg_write_m(RTL837X_REG_LED_GLB_IO_EN);
)
