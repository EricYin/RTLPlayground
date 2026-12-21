#include "rtl837x_common.h"
#include "rtl837x_regs.h"
#include "rtl837x_sfr.h"
#include "rtl837x_port.h"

#pragma codeseg BANK5
#pragma constseg BANK5

extern __xdata uint8_t sfr_data[4];

/* TBL_CTRL and STAT_GET both clear bit 0 when the result is ready.
 * Check before issuing a command too, including after a previous timeout. */
static bool wait_idle(uint16_t reg)
{
	for (uint16_t polls = 0; polls < 1024; polls++) {
		reg_read_m(reg);
		if (!(sfr_data[3] & TBL_EXECUTE))
			return true;
	}
	return false;
}

bool port_table_ready(void) __banked
{
	return wait_idle(RTL837X_TBL_CTRL);
}

bool port_stat_get(uint8_t counter, uint8_t port) __banked __reentrant
{
	if (!wait_idle(RTL837X_STAT_GET))
		return false;
	REG_WRITE(RTL837X_STAT_GET, 0, 0, counter >> 3, (counter << 5) | (port << 1) | 1);
	return wait_idle(RTL837X_STAT_GET);
}
