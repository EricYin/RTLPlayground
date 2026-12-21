#include "rtl837x_common.h"
#include "rtl837x_regs.h"
#include "rtl837x_sfr.h"
#include "rtl837x_port.h"
#include "machine.h"

#pragma codeseg BANK5
#pragma constseg BANK5

extern __xdata uint8_t sfr_data[4];

/* Check before and after each operation. Flush uses bit 16, while
 * TBL_CTRL and STAT_GET use bit 0. The SFR mirror is big endian. */
static bool wait_idle(uint16_t reg, uint8_t byte) __reentrant
{
	for (uint16_t polls = 0; polls < 1024; polls++) {
		reg_read_m(reg);
		if (!(sfr_data[byte] & 1))
			return true;
	}
	return false;
}

bool port_table_ready(void) __banked
{
	return wait_idle(RTL837X_TBL_CTRL, 3);
}

bool port_stat_get(uint8_t counter, uint8_t port) __banked __reentrant
{
	if (!wait_idle(RTL837X_STAT_GET, 3))
		return false;
	REG_WRITE(RTL837X_STAT_GET, 0, 0, counter >> 3, (counter << 5) | (port << 1) | 1);
	return wait_idle(RTL837X_STAT_GET, 3);
}

static bool l2_flush(uint16_t ports)
{
	if (!wait_idle(RTL837x_L2_TBL_FLUSH_CTRL, 1))
		return false;
	REG_SET(RTL837x_L2_TBL_FLUSH_CNF, 0); /* port-based, dynamic entries */
	REG_SET(RTL837x_L2_TBL_FLUSH_CTRL, L2_TBL_FLUSH_EXEC | ports);
	return wait_idle(RTL837x_L2_TBL_FLUSH_CTRL, 1);
}

void port_l2_forget_port(uint8_t port) __banked
{
	l2_flush((uint16_t)1 << port);
}

bool port_l2_forget(void) __banked
{
	return l2_flush(MACHINE_PORT_MASK);
}
