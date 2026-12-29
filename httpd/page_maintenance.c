#include "rtl837x_common.h"
#include "rtl837x_flash.h"
#include "rtl837x_cabletest.h"
#include "cmd_parser.h"
#include "machine.h"
#include "page_impl.h"
#include "debug.h"
#ifdef POE_ENABLED
#include "poe.h"
#endif

#pragma codeseg BANK5
#pragma constseg BANK5

extern __code const struct machine machine;
extern __xdata uint8_t outbuf[TCP_OUTBUF_SIZE];
extern __xdata uint16_t slen;
extern __xdata uint16_t cont_len;
extern __xdata uint8_t cmd_history[CMD_HISTORY_SIZE];
extern __xdata uint16_t cmd_history_ptr;
extern __xdata struct flash_region_t flash_region;

#ifdef POE_ENABLED
void send_poe(void) __banked
{
	static __xdata uint8_t port;

	slen = strtox(outbuf, HTTP_RESPONSE_JSON);
	char_to_html('[');
	for (port = 0; port < POE_PORT_COUNT; port++) {
		if (port)
			char_to_html(',');
		str_code_to_html("{\"port\":");
		itoa_html(port + 1);
		if (poe_get_port(port)) {
			str_code_to_html(",\"admin\":");
			bool_to_json(poe_status.admin);
			str_code_to_html(",\"on\":");
			bool_to_json(poe_status.on);
			str_code_to_html(",\"class\":");
			itoa_html(poe_status.class_id);
			str_code_to_html(",\"v\":");
			itoa_html(poe_status.volts);
			str_code_to_html(",\"ma\":");
			itoa16_html(poe_status.milliamps);
#ifdef POE_IP808AR
			str_code_to_html(",\"prio\":");
			itoa_html(poe_priority[port]);
			str_code_to_html(",\"shed\":");
			bool_to_json(poe_status.shed);
#endif
		}
		char_to_html('}');
	}
	char_to_html(']');
}
#endif

#define CONFIG_CHUNK 128
void send_config(void) __banked
{
	/* The whole sector fits after the response header. Stop reading at
	 * the first chunk with a terminator, including for an empty config. */
	_Static_assert(TCP_OUTBUF_SIZE >= CONFIG_LEN + 128, "configuration response buffer");
	_Static_assert(CONFIG_LEN % CONFIG_CHUNK == 0, "whole configuration chunks");
	__xdata uint16_t offset;
	slen = strtox(outbuf, HTTP_RESPONSE_TXT);
	cont_len = 0;
	for (offset = 0; offset < CONFIG_LEN; offset += CONFIG_CHUNK) {
		flash_region.addr = CONFIG_START + offset;
		flash_region.len = CONFIG_CHUNK;
		__xdata uint8_t *dst = outbuf + slen;
		if (!flash_read_bulk_checked(dst)) {
			slen = strtox(outbuf, "HTTP/1.1 503 Service Unavailable\r\nConnection: close\r\n"
				      "Content-Type: text/plain\r\n\r\nFlash controller timeout\n");
			return;
		}
		uint8_t i;
		for (i = 0; i < CONFIG_CHUNK && dst[i]; i++)
			;
		slen += i;
		if (i < CONFIG_CHUNK)
			return;
	}
}

void send_cmd_log(void) __banked
{
	dbg_string("send_cmd_log called\n");
	slen = strtox(outbuf, HTTP_RESPONSE_TXT);
	__xdata uint16_t p = (cmd_history_ptr + 1) & CMD_HISTORY_MASK;
	__xdata uint8_t found_begin = 0;
	dbg_string("History ptr: ");
	dbg_short(cmd_history_ptr); dbg_char('\n');
	while (p != cmd_history_ptr && slen < TCP_OUTBUF_SIZE) {
		if (!cmd_history[p] || cmd_history[p] == '\n')
			found_begin = 1;
		if (found_begin && cmd_history[p])
			outbuf[slen++] = cmd_history[p];
		p = (p + 1) & CMD_HISTORY_MASK;
	}
}

void send_cabletest(void) __banked
{
	slen = strtox(outbuf, HTTP_RESPONSE_JSON);
	str_code_to_html("{\"state\":\"");
	if (ct_state)
		str_code_to_html("running");
	else if (!ct_have)
		str_code_to_html("idle");
	else if (ct_valid)
		str_code_to_html("done");
	else
		str_code_to_html("timeout");
	str_code_to_html("\",\"port\":");
	itoa_html(ct_state || ct_have ? machine.log_to_phys_port[ct_port] : 0);
	str_code_to_html(",\"supported\":[");
	__bit first = true;
	for (uint8_t port = MACHINE_MIN_PORT; port <= MACHINE_MAX_PORT; port++) {
		if (!cabletest_supported(port))
			continue;
		if (!first)
			char_to_html(',');
		first = false;
		itoa_html(machine.log_to_phys_port[port]);
	}
	str_code_to_html("],\"pairs\":[");
	if (!ct_state && ct_have && ct_valid) {
		for (uint8_t pair = 0; pair < 4; pair++) {
			if (pair)
				char_to_html(',');
			str_code_to_html("{\"status\":");
			itoa_html(ct_result[pair]);
			str_code_to_html(",\"distance_dm\":");
			if (ct_result[pair] >= CABLE_RESULT_OPEN && ct_result[pair] <= CABLE_RESULT_MISMATCH)
				itoa16_html(ct_len[pair]);
			else
				str_code_to_html("null");
			char_to_html('}');
		}
	}
	str_code_to_html("]}");
}
