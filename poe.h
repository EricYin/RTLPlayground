#ifndef POE_H
#define POE_H

#include "stdbool.h"
#include "stdint.h"

#define POE_PORT_COUNT 8

#ifdef POE_IP808AR
struct ip808ar_config {
	uint8_t i2c, addr;
	uint8_t hold, pulse;
	uint8_t led, max_led;
	uint16_t budget_w;
	uint16_t master_ctrl;
};

extern __code const struct ip808ar_config ip808ar;
enum poe_priority { POE_HIGH, POE_MEDIUM, POE_LOW };
extern __xdata uint8_t poe_priority[POE_PORT_COUNT];
void poe_poll(void) __banked;
#endif

struct poe_port_status {
#ifdef POE_IP808AR
	bool shed;
#endif
	bool admin;
	bool on;
	uint8_t class_id;
	uint8_t volts;
	uint16_t milliamps;
};

extern __xdata struct poe_port_status poe_status;
extern __xdata uint8_t poe_enabled_ports;

void poe_bringup(void) __banked;
bool poe_set_port(uint8_t port, __xdata bool enabled) __banked;
bool poe_get_port(uint8_t port) __banked;

#endif
