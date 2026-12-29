#define MACHINE_CHIPSET RTL8372
#include "machine_defs.h"
#include "rtl837x_phy.h"
#include "phy.h"

__code const struct machine machine = {
	MACHINE_COMMON_SETTING,
	.flash_sio = 1,
	// V3.0.2 at 0xafcd3 selects 10GBASE-R on SDS0 and the RTL8221B on SDS1.
	.log_to_phys_port = {NOP, NOP, NOP, 6, 1, 2, 3, 4, 5},
	.sds_settings[0].usage = SDS_SFP,
	.sds_settings[0].sds_settings_t.sfp.pin_detect = GPIO50_I2C_SCL2_UART1_TX,
	.sds_settings[0].sds_settings_t.sfp.pin_los = GPIO51_I2C_SDA2_UART1_RX,
	.sds_settings[0].sds_settings_t.sfp.pin_tx_disable = GPIO_NA,
	.sds_settings[0].sds_settings_t.sfp.i2c = I2CBUS(GPIO47_I2C_SDA0, GPIO46_I2C_SCL0),
	.sds_settings[1] = EPHY_RTL8221B(PHY_ADDR_RTL8221B_DEFAULT, GPIO_NA),
	.sds_flags = {SDS_USE_AN_PATCH_B | SDS_RECOVER_LINK, SDS_USE_AN_PATCH_B | SDS_RECOVER_LINK},
	// The factory button handler at 0x47612 samples GPIO36 low.
	.reset_pin = GPIO36_PWM_OUT,
	.high_leds = { .mux = LED_27 | LED_29, .enable = LED_29 },
	.port_led_set = {0, 0, 0, 1, 0, 0, 0, 0, 0},
	.led_sets = {
		{
			// RJ45 LED0 is yellow at lower speeds, LED2 is green at 2.5G.
			LEDS_1G | LEDS_TWO_PAIR_1G | LEDS_500M | LEDS_100M | LEDS_10M |
				LEDS_LINK | LEDS_ACT,
			0,
			LEDS_2G5 | LEDS_TWO_PAIR_2G5 | LEDS_LINK | LEDS_ACT,
			0,
		}, {
			// SFP+ LED0 retains the factory all-rate link/activity mask.
			LEDS_10G | LEDS_5G | LEDS_TWO_PAIR_5G | LEDS_2G5 | LEDS_TWO_PAIR_2G5 |
				LEDS_1G | LEDS_TWO_PAIR_1G | LEDS_500M | LEDS_100M | LEDS_10M |
				LEDS_LINK | LEDS_ACT,
			0, 0, 0,
		},
	},
};

MACHINE_CUSTOM_INIT(
	// The SFP+ RX pair needs the 8b/10b swap even on non-N silicon.
	sds_modify(0, 0, 0, BITU16(9), BITU16(9));
	reg_bit_set(RTL837X_REG_LED_GLB_ACTIVE, 29);

	// The factory init selects the alternate function for pads 0 through 8.
	reg_read_m(RTL837X_REG_LED_GLB_IO_EN);
	sfr_mask_data(0, 0xff, 0);
	sfr_mask_data(1, 0x01, 0);
	reg_write_m(RTL837X_REG_LED_GLB_IO_EN);

	reg_read_m(RTL837X_PIN_MUX_0);
	sfr_mask_data(0, 0xff, 0xff);
	sfr_mask_data(1, 0x01, 0x01);
	reg_write_m(RTL837X_PIN_MUX_0);
)

// V3.0.2 appends these four PHY writes to the MAC table at 0xaff3c.
#pragma codeseg BANK5

void machine_serdes_config(uint8_t sds, enum sds_modes mode) __banked
{
	(void)mode;
	sds_write_v(sds, 0x06, 0x12, 0x5078);
	sds_write_v(sds, 0x06, 0x03, 0xc45c);
	sds_write_v(sds, 0x06, 0x1e, 0x000c);
	sds_write_v(sds, 0x06, 0x1f, 0x2100);
}

// SMI2 exposes the external PHY link status through MMD30.7582.
// Return the same speed and duplex layout as MMD31.PHYSR on ports 1-4.
uint16_t machine_phy_status(uint8_t port) __banked
{
	if (port != MAC_SDS1) {
		phy_read(port, PHY_MMD31, PHY_MMD31_PHYSR);
		return SFR_DATA_U16;
	}
	phy_read(port, PHY_MMD30, 0x7582);
	uint16_t status = SFR_DATA_U16;
	if (status == 0xffff || !(status & BITU16(4)))
		return 0xffff;
	return ((status & 0x3000) >> 3) | ((status & 3) << 4) |
		((status & BITU16(2)) ? PHYSR_FULL_DUPLEX : 0);
}

// V3.0.2 10GBASE-R power sequence and settling times, also reported in
// coolsnowwolf/RTLPlayground#32. Each pair controls a two-bit FRC field.
static void force_step(uint8_t sds, uint8_t shift, uint8_t value, uint8_t ticks)
{
	sds_modify(sds, SDS_PAGE_FRC, SDS_REG_FRC, 3u << shift, (uint16_t)value << shift);
	delay(ticks);
}

void machine_serdes_10g_start(uint8_t sds) __banked
{
	// Leave 1f.0b at the MAC table's 0x0003 during power-up.
	delay(5 * SYS_TICK_HZ);
	force_step(sds, 4, 3, 10);
	force_step(sds, 4, 1, 100);
	force_step(sds, 6, 1, 10);
	force_step(sds, 6, 3, 100);
	force_step(sds, 10, 3, 10);
	force_step(sds, 10, 1, 10);
	force_step(sds, 10, 1, 10);
	force_step(sds, 10, 3, 100);
	force_step(sds, 10, 0, 10);
	force_step(sds, 6, 3, 10);
	force_step(sds, 6, 1, 100);
	force_step(sds, 6, 0, 10);
	force_step(sds, 4, 1, 10);
	force_step(sds, 4, 3, 100);
	force_step(sds, 4, 0, 100);
	sds_write_v(sds, 0x1f, 0, 0x000b);
	delay(10);
	sds_write_v(sds, 0x1f, 0, 0);
	delay(10);
	sds_modify(sds, 0, 0, BITU16(8), BITU16(8));
}

// Adapted from coolsnowwolf/RTLPlayground 89d4e610.
// The OEM V3.0.2 revision-9 branch at 0xd944d calls 0xd7b1a.
static const __code uint16_t rtl8221b_sds_fw[] = {
	0xe005, 0xe007, 0xe01b, 0xe072, 0xe080, 0xc602, 0xbe00, 0x5cfc,
	0xc113, 0x6380, 0x1316, 0xf004, 0x1304, 0xf002, 0xe002, 0xc10b,
	0xc009, 0x9900, 0xc10a, 0x9902, 0xc104, 0xc002, 0xb800, 0x5e6a,
	0xebe6, 0xde20, 0xd455, 0xd433, 0x8020, 0x1704, 0xf003, 0xc04f,
	0xe04c, 0xc0f7, 0xc14d, 0x9900, 0x49d1, 0xf104, 0x49ef, 0xf102,
	0xe00c, 0x49da, 0xf106, 0x49d2, 0xf108, 0x49d3, 0xf106, 0xe009,
	0x1816, 0x4198, 0x1a05, 0xe02e, 0x181f, 0x1a00, 0x4198, 0xe010,
	0x1804, 0x4198, 0x1a04, 0xe001, 0xc034, 0xe815, 0x4813, 0xe81b,
	0xc031, 0xe811, 0x481c, 0x489d, 0x4816, 0xe815, 0xe01b, 0xc029,
	0xe80a, 0x4893, 0xe810, 0xc026, 0xe806, 0x489c, 0x489d, 0x4816,
	0xe80a, 0xe010, 0x9890, 0x1801, 0x988e, 0x708e, 0x4980, 0xf1fe,
	0x7194, 0xff80, 0x9992, 0x1803, 0x988e, 0x708e, 0x4980, 0xf1fe,
	0xff80, 0xc011, 0xc111, 0x9900, 0xc010, 0x7100, 0x4895, 0x4896,
	0x4897, 0x4898, 0x9900, 0xc002, 0xb800, 0x5e24, 0x5d6a, 0x0002,
	0x003f, 0x0040, 0xe86c, 0xa000, 0xb408, 0xc00e, 0x7100, 0x4894,
	0x9900, 0x181f, 0x0801, 0x1000, 0xf1fe, 0x7196, 0x4890, 0x9996,
	0xc002, 0xb800, 0x5d38, 0xd600, 0x9996, 0xc00b, 0x7100, 0x4991,
	0xf005, 0xc0fa, 0x7100, 0x4814, 0x9900, 0xc002, 0xb800, 0x5f9c,
	0xe908,
};

static const __code uint16_t rtl8221b_sds_cfg[] = {
	0x8000, 0x5cca, 0x5e68, 0x5d66, 0x5d32, 0x5f9a
};

bool machine_phy_init(uint8_t mac) __banked
{
	if (mac != MAC_SDS1)
		return false;
	phy_read(mac, PHY_MMD_PMAPMD, 2);
	if (SFR_DATA_U16 != 0x001c)
		return false;
	phy_read(mac, PHY_MMD_PMAPMD, 3);
	// Revision 10 uses the normal PHY setup without the revision 9 program.
	if (SFR_DATA_U16 == 0xc84a)
		return true;
	if (SFR_DATA_U16 != 0xc849)
		return false;

	// Skip the readiness wait on warm boots with a running PHY.
	phy_read(mac, PHY_MMD30, 0x7e24);
	if (SFR_DATA_U16 == 0x001f)
		return true;

	// SMI2 can return a constant 0x1040 for MMD31 even with a live PHY.
	// Bound the wait, then check the actual MMD30 activation register.
	for (uint8_t retry = 0; retry < 100; retry++) {
		phy_read(mac, PHY_MMD31, 0xa420);
		if ((SFR_DATA_U16 & 3) == 3 && SFR_DATA_U16 != 0xffff)
			break;
		delay(1);
	}
	// A warm SoC reset can leave the PHY running. Never replay an active image.
	phy_read(mac, PHY_MMD30, 0x7e24);
	if (SFR_DATA_U16 == 0x001f)
		return true;
	if (SFR_DATA_U16 == 0xffff)
		return false;
	print_string("RTL8221B c849 SDS FW start\n");
	phy_write(mac, PHY_MMD30, 0x7e24, 0);
	for (uint8_t i = 0; i < sizeof(rtl8221b_sds_fw) / sizeof(rtl8221b_sds_fw[0]); i++)
		phy_write(mac, PHY_MMD30, 0x7c00 + i, rtl8221b_sds_fw[i]);
	for (uint8_t i = 0; i < sizeof(rtl8221b_sds_cfg) / sizeof(rtl8221b_sds_cfg[0]); i++)
		phy_write(mac, PHY_MMD30, 0x7e13 + i, rtl8221b_sds_cfg[i]);
	phy_write(mac, PHY_MMD30, 0x7e24, 0x001f);
	phy_read(mac, PHY_MMD30, 0x7e24);
	uint16_t control = SFR_DATA_U16;
	print_string("SDS FW 7e24=");
	print_byte(control >> 8);
	print_byte(control);
	write_char('\n');
	if (control == 0xffff || (control & 0x1f) != 0x1f)
		return false;

	for (uint8_t i = 0; i < sizeof(rtl8221b_sds_fw) / sizeof(rtl8221b_sds_fw[0]); i++) {
		phy_read(mac, PHY_MMD30, 0x7c00 + i);
		if (SFR_DATA_U16 != rtl8221b_sds_fw[i]) {
			print_string("SDS FW readback mismatch at 7c");
			print_byte(i);
			write_char('\n');
			// The data window might be write-only after activation.
			return true;
		}
	}
	print_string("SDS FW 145 words verified\n");
	return true;
}
