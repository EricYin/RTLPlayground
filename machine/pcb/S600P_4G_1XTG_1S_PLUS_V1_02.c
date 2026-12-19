#define MACHINE_CHIPSET RTL8372
#include "machine_defs.h"
#include "rtl837x_phy.h"

static __code const struct phy_settings_rtl8261be rtl8261be_settings = {
	.serdes_hso_inv = true,
	.serdes_hsi_inv = false,
};

__code const struct machine machine = {
	MACHINE_COMMON_SETTING,
	.mac_flash_offset = 0x1fc000,
	.log_to_phys_port = {NOP, NOP, NOP, 6, 1, 2, 3, 4, 5},
	// Port 6, 10GBASE-T
	.sds_settings[0] = EPHY_RTL8261BE(PHY_ADDR_RTL8261BE_MAC3_DEFAULT, GPIO_NA, rtl8261be_settings),
	// Port 5, SFP+
	.sds_settings[1].usage = SDS_SFP,
	.sds_settings[1].sds_settings_t.sfp.pin_detect = GPIO30_ACL_BIT3_EN,
	.sds_settings[1].sds_settings_t.sfp.pin_los = GPIO37,
	.sds_settings[1].sds_settings_t.sfp.pin_tx_disable = GPIO_NA,
	.sds_settings[1].sds_settings_t.sfp.i2c = I2CBUS(GPIO39_I2C_SDA4, GPIO40_I2C_SCL3_MDC1),
	.reset_pin = GPIO54_ACL_BIT2_EN,
	.high_leds = { .mux = LED_28_SYS | LED_29, .enable = LED_28_SYS | LED_29 },
	.port_led_set = {[MAC_SDS0] = 1, [MAC_SDS1] = 2},
	.led_sets = {
		{ /* Ports 1–4: link/activity and the two speed groups on the panel */
			LEDS_2G5 | LEDS_1G | LEDS_100M | LEDS_10M | LEDS_LINK | LEDS_ACT,
			LEDS_2G5 | LEDS_1G | LEDS_LINK,
			LEDS_100M | LEDS_10M | LEDS_LINK,
			0,
		}, { /* Port 6: link/activity, 10G and 5G/2.5G */
			LEDS_10G | LEDS_5G | LEDS_2G5 | LEDS_1G | LEDS_100M | LEDS_10M | LEDS_LINK | LEDS_ACT,
			LEDS_10G | LEDS_LINK,
			LEDS_5G | LEDS_2G5 | LEDS_LINK,
			0,
		},
		{ /* SFP+ speed indicators, labelled 10G/5G and 2.5G/1G */
			0,
			LEDS_10G | LEDS_5G | LEDS_LINK | LEDS_ACT,
			LEDS_2G5 | LEDS_1G | LEDS_LINK | LEDS_ACT,
			0,
		},
	},
};
