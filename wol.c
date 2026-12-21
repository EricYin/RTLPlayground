#include "rtl837x_common.h"
#include "rtl837x_port.h"
#include "ntp.h"
#include "wol.h"

#pragma codeseg BANK4
#pragma constseg BANK4

#define WOL_ETHERTYPE 0x0842
#define WOL_FRAME_LEN (ETHER_HEADER_SIZE + 102)

extern __xdata uint16_t management_vlan;
extern __xdata uint8_t sfr_data[4];

__xdata struct wol_host wol_hosts[WOL_HOST_MAX];
/* TX DMA rounds up to an 8-byte boundary. Keep uIP's RX buffer intact. */
static __xdata uint8_t wol_frame[RTL_FRAME_DESC_SIZE + WOL_FRAME_LEN + 7];

void wol_init(void) __banked
{
	for (uint8_t i = 0; i < WOL_HOST_MAX; i++)
		wol_hosts[i].name_hex[0] = 0;
}

void wol_send(const __xdata uint8_t *mac, uint16_t vlan) __banked __reentrant
{
	__xdata uint8_t *p = &wol_frame[RTL_FRAME_DESC_SIZE];
	memset(p, 0xff, 6);
	memcpy(p + 6, uip_ethaddr.addr, 6);
	p[12] = WOL_ETHERTYPE >> 8;
	p[13] = WOL_ETHERTYPE & 0xff;
	p += ETHER_HEADER_SIZE;
	memset(p, 0xff, 6);
	for (uint8_t n = 0; n < 16; n++)
		memcpy(p + 6 + n * 6, mac, 6);
	tcpip_output_vlan(wol_frame, WOL_FRAME_LEN, vlan);
}

void wol_tick(void) __banked __reentrant
{
	uint16_t day = 0, minute = 0;
	if (!ntp_state.synced)
		return;

	for (uint8_t i = 0; i < WOL_HOST_MAX; i++) {
		__xdata struct wol_host *host = &wol_hosts[i];
		if (!host->name_hex[0] || host->minute == WOL_NO_TIME)
			continue;
		if (!day) {
			uint32_t local_minutes = ntp_local_time(0) / 60;
			day = local_minutes / 1440 + 1;
			minute = local_minutes % 1440;
		}
		if (host->minute != minute || host->last_day >= day)
			continue;

		uint16_t vlan = host->vlan;
		if (vlan == WOL_MANAGEMENT_VLAN)
			vlan = management_vlan;
		else if (vlan) {
			if (vlan_get(vlan) || !(sfr_data[0] & 0x02))
				continue;
		}
		host->last_day = day;
		wol_send(host->mac, vlan);
	}
}
