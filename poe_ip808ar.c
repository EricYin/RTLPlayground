/*
 * IC+ IP808AR, adapted from SkyBlue997's coolsnowwolf/RTLPlayground #45.
 * This code is in the Public Domain. See doc/poe-ip808ar.md.
 */
#include "rtl837x_common.h"
#include "rtl837x_regs.h"
#include "rtl837x_sfr.h"
#include "rtl837x_pins.h"
#include "poe.h"

#pragma codeseg BANK1
#pragma constseg BANK1

#define PAGE_STATUS 0x04
#define PAGE_PORT   0x44
#define MARK        0x06
#define CONFIGURED  0xa5
#define POWER_ON    0x82
#define EVENT       0x90
#define ENABLE      0x98
#define PD_CLASS    0x88
#define CURRENT     0xa0
#define VOLTAGE     0xe0

__xdata struct poe_port_status poe_status;
__xdata uint8_t poe_enabled_ports;
__xdata uint8_t poe_priority[POE_PORT_COUNT];

static __xdata bool ready, valid;
static __xdata uint8_t powered, shed, volts;
static __xdata uint16_t current[POE_PORT_COUNT];
static __xdata uint8_t classes[POE_PORT_COUNT / 2];

// Only the PSE uses this bus clock. Restore it even after a timeout.
static bool transfer(uint8_t reg, __xdata uint8_t len)
{
	REG_SET(RTL837X_REG_I2C_CTRL2, 1);
	bool ok = i2c_transfer(ip808ar.i2c, ip808ar.addr, reg, len);
	REG_SET(RTL837X_REG_I2C_CTRL2, 0);
	return ok;
}

static bool write_reg(uint8_t reg, __xdata uint8_t value)
{
	REG_WRITE(RTL837X_REG_I2C_OUT, 0, 0, 0, value);
	return transfer(reg, 0);
}

static bool read_reg(uint8_t reg)
{
	if (!transfer(reg, 1))
		return false;
	reg_read(RTL837X_REG_I2C_OUT);
	return true;
}

// Big-endian 12-bit samples arrive low-address byte first.
static uint16_t read_sample(uint8_t reg)
{
	if (!transfer(reg, 2))
		return UINT16_MAX;
	reg_read(RTL837X_REG_I2C_OUT);
	return ((uint16_t)(SFR_DATA_0 & 0x0f) << 8) | SFR_DATA_8;
}

// PAGE_PORT must be selected. Never publish a change before readback.
static bool set_enable(uint8_t port, __xdata bool enabled)
{
	if (write_reg(ENABLE + port, enabled) && read_reg(ENABLE + port) &&
	    (SFR_DATA_0 & 1) == enabled)
		return true;
	ready = false;
	return false;
}

static bool configure(void)
{
	if (!write_reg(0, PAGE_PORT) ||
	    !write_reg(0x40, 0x07) || !write_reg(0x41, 0xff) ||
	    !write_reg(0x69, 0) || !write_reg(0x01, 0x42) || !write_reg(0x10, 0) ||
	    !write_reg(0, PAGE_STATUS) || !write_reg(0x3e, 0xbf) ||
	    !read_reg(0xe3) || !write_reg(0xe3, SFR_DATA_0 | 0x20) ||
	    !write_reg(0xe4, 0x10) || !write_reg(0x25, 0xff) || !write_reg(0, PAGE_PORT))
		return false;
	for (uint8_t port = 0; port < POE_PORT_COUNT; port++)
		if (!set_enable(port, (poe_enabled_ports >> port) & 1))
			return false;
	return write_reg(MARK, CONFIGURED);
}

void poe_bringup(void) __banked
{
	gpio_output_setup(ip808ar.hold, true);
	delay(20);
	gpio_output(ip808ar.hold, false);
	gpio_output_setup(ip808ar.pulse, true);
	// Match the factory burst of 20 pulses, ending high.
	for (uint8_t i = 0; i < 39; i++) {
		for (uint16_t n = 0; n < 500; n++)
			reg_read(RTL837X_REG_GPIO_32_63_INPUT);
		gpio_output(ip808ar.pulse, i & 1);
	}
	gpio_output(ip808ar.pulse, true);
	delay(40);
	ready = false;
	shed = 0;
	poe_poll();
}

bool poe_set_port(uint8_t port, __xdata bool enabled) __banked
{
	if (port >= POE_PORT_COUNT || !ready || !write_reg(0, PAGE_PORT) ||
	    !set_enable(port, enabled))
		return false;
	uint8_t mask = 1u << port;
	if (enabled)
		poe_enabled_ports |= mask;
	else {
		poe_enabled_ports &= ~mask;
		powered &= ~mask;
	}
	shed &= ~mask;
	return true;
}

bool poe_get_port(uint8_t port) __banked
{
	if (port >= POE_PORT_COUNT || !valid || !ready)
		return false;
	uint8_t mask = 1u << port;
	poe_status.admin = (poe_enabled_ports & mask) != 0;
	poe_status.shed = (shed & mask) != 0;
	poe_status.on = (powered & mask) != 0;
	poe_status.volts = poe_status.on ? volts : 0;
	poe_status.milliamps = poe_status.on ? current[port] >> 2 : 0;
	poe_status.class_id = poe_status.on ? (classes[port >> 1] >> ((port & 1) * 4)) & 7 : 0xff;
	return true;
}

static bool check_events(void)
{
	if (ready) {
		if (!write_reg(0, PAGE_PORT) || !read_reg(MARK))
			return false;
		ready = SFR_DATA_0 == CONFIGURED;
	}
	if (!ready) {
		ready = configure();
		if (!ready)
			return false;
	}
	for (uint8_t port = 0; port < POE_PORT_COUNT; port++) {
		if (!read_reg(EVENT + port))
			return false;
		if (!(SFR_DATA_0 & 0x80))
			continue;
		if (!write_reg(ENABLE + port, 0) || !write_reg(EVENT + port, 0xa0) ||
		    !set_enable(port, (poe_enabled_ports >> port) & 1)) {
			ready = false;
			return false;
		}
	}
	if (!read_reg(POWER_ON))
		return false;
	powered = SFR_DATA_0;
	return true;
}

void poe_poll(void) __banked
{
	valid = false;
	if (!check_events())
		return;
	if (!write_reg(0, PAGE_STATUS))
		return;
	uint16_t voltage = read_sample(VOLTAGE);
	if (voltage == UINT16_MAX)
		return;
	volts = voltage >> 4;

	// Among equally low priorities, shed the highest numbered port first.
	uint16_t sum = 0;
	uint8_t victim = POE_PORT_COUNT;
	for (uint8_t port = 0; port < POE_PORT_COUNT; port++) {
		if (!(powered & (1u << port)))
			continue;
		current[port] = read_sample(CURRENT + 2 * port);
		if (current[port] == UINT16_MAX)
			return;
		sum += current[port];
		if (victim == POE_PORT_COUNT || poe_priority[port] >= poe_priority[victim])
			victim = port;
	}
	// Keep the full 1/16 V and 1/4 mA resolution for the budget comparison.
	uint32_t power = (uint32_t)sum * voltage;
	uint32_t limit = (uint32_t)ip808ar.budget_w * 64000UL;
	if (power > limit) {
		if (!poe_set_port(victim, false))
			return;
		shed |= 1u << victim;
	}
	gpio_output(ip808ar.max_led, power + 7UL * 64000UL > limit);
	for (uint8_t port = 0; port < POE_PORT_COUNT; port++)
		gpio_output(ip808ar.led + port, (powered >> port) & 1);

	for (uint8_t i = 0; i < sizeof(classes); i++) {
		if (!(powered & (3u << (2 * i))))
			continue;
		if (!read_reg(PD_CLASS + i))
			return;
		classes[i] = SFR_DATA_0;
	}
	valid = true;
}
