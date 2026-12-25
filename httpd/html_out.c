#include "stdint.h"
#include "rtl837x_common.h"
#include "page_impl.h"

extern __xdata uint8_t outbuf[TCP_OUTBUF_SIZE];
extern __xdata uint16_t slen;

__code const uint8_t * __code const HTTP_RESPONSE_JSON = "HTTP/1.1 200 OK\r\nConnection: close\r\nContent-Type: application/json\r\n\r\n";
__code const uint8_t * __code const HTTP_RESPONSE_TXT = "HTTP/1.1 200 OK\r\nConnection: close\r\nContent-Type: text/plain\r\n\r\n";

void bool_to_json(char c)
{
	str_code_to_html(c ? "true" : "false");
}

//  Convert uint8_t to ascii HEX char.
void byte_to_html(uint8_t val)
{
	outbuf[slen++] = itohex(val >> 4);
	outbuf[slen++] = itohex(val);
}

void char_to_html(char c)
{
	outbuf[slen++] = c;
}

void itoa_html(uint8_t v)
{
	if (v >= 100)
		char_to_html('0' + v / 100);
	if (v >= 10)
		char_to_html('0' + (v / 10) % 10);
	char_to_html('0' + v % 10);
}

void itoa16_html(uint16_t v)
{
	if (v < 256) {
		itoa_html(v);
		return;
	}

	/* Emit the leading group, then exactly two digits per remaining pair. */
	uint16_t high = v / 100;
	uint8_t low = v - high * 100;
	if (high >= 100) {
		uint8_t first = high / 100;
		char_to_html('0' + first);
		high -= first * 100;
		char_to_html('0' + (uint8_t)high / 10);
		char_to_html('0' + (uint8_t)high % 10);
	} else {
		itoa_html(high);
	}
	char_to_html('0' + low / 10);
	char_to_html('0' + low % 10);
}

void str_code_to_html(__code const char *s)
{
	while (*s) char_to_html(*s++);
}
