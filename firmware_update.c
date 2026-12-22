#include "stdint.h"
#include "rtl837x_common.h"
#include "rtl837x_flash.h"
#include "rtl837x_regs.h"

extern __xdata uint32_t flash_size;
extern __xdata uint16_t crc_value;
extern __xdata uint8_t flash_buf[FLASH_BUF_SIZE];
extern __xdata struct flash_region_t flash_region;
void crc16_bank1(__xdata uint8_t *v) __naked;

void check_and_flash_update_image(void)
{
	if (!flash_read_jedecid_checked()) {
		print_string("Flash controller timeout; update check skipped.\n");
		return;
	}

	print_string(get_flash_size_str()); print_string(" flash size detected. (1 MB is needed for image updating)\n");
	if (flash_size < FIRMWARE_UPLOAD_START*2) {
		print_string("Flash too small for updating; skipping update check\n");
		return;
	}

	print_string("Checking for update image in flash... ");
	flash_region.addr = FIRMWARE_UPLOAD_START;
	flash_region.len = 0x100;
	if (!flash_read_bulk_checked(flash_buf)) {
		print_string("Flash controller timeout while reading update header.\n");
		return;
	}
	if (flash_buf[0] == 0x00 && flash_buf[1] == 0x40) {
		__xdata uint32_t dest = 0x0;
		__xdata uint32_t source = FIRMWARE_UPLOAD_START;
		__xdata uint16_t i = 0;
		__xdata uint16_t j = 0;
		__xdata uint8_t * __xdata bptr;
		print_string("found update image!\nChecking integrity");
		if (!flash_init_checked(0)) {
			print_string("Flash controller timeout; update stopped.\n");
			return;
		}
		set_sys_led_state(SYS_LED_FAST);
		crc_value = 0x0000;
		for (i = 0; i < 1024; i++) {
			flash_region.addr = source;
			flash_region.len = FLASH_BUF_SIZE;
			if (!flash_read_bulk_checked(flash_buf)) {
				print_string("Flash controller timeout while checking update image.\n");
				return;
			}
			bptr = flash_buf;
			for (j = 0; j < FLASH_BUF_SIZE; j++)
				crc16_bank1(bptr++);
			source += FLASH_BUF_SIZE;
			if (i % 16 == 0)
				write_char('.');
		}
		if (crc_value == 0xb001) {
			print_string("Checksum OK.\nUpdate in progress, moving firmware to start of flash");
			source = FIRMWARE_UPLOAD_START;
			for (i = 0; i < CONFIG_START/FLASH_BUF_SIZE; i++) {
				flash_region.addr = source;
				flash_region.len = FLASH_BUF_SIZE;
				if (!flash_read_bulk_checked(flash_buf)) {
					print_string("Flash controller timeout while copying update image.\n");
					return;
				}
				if (i % 8 == 0) {
					flash_region.addr = dest;
					if (!flash_sector_erase_checked()) {
						print_string("Flash controller timeout while erasing update target.\n");
						return;
					}
					if (i % 16 == 0)
						write_char('.');
				}
				flash_region.addr = dest;
				flash_region.len = FLASH_BUF_SIZE;
				if (!flash_write_bytes_checked(flash_buf)) {
					print_string("Flash controller timeout while writing update image.\n");
					return;
				}
				dest += FLASH_BUF_SIZE;
				source += FLASH_BUF_SIZE;
			}
			print_string("Done.\nDeleting uploaded flash image");
			dest = FIRMWARE_UPLOAD_START;
			for (register uint8_t i = 0; i < 128; i++) {
				flash_region.addr = dest;
				if (!flash_sector_erase_checked()) {
					print_string("Flash controller timeout while clearing update image.\n");
					return;
				}
				dest += 0x1000;
				if (i % 4 == 0)
					write_char('.');
			}
			print_string("Done.\nResetting now");
			delay(200);
			reset_chip();
		}
		print_string("Checksum incorrect, please upload the image again\n");
		print_string("Erasing bad uploaded flash image\n");
		dest = FIRMWARE_UPLOAD_START;
		for (register uint8_t i = 0; i < 128; i++) {
			flash_region.addr = dest;
			if (!flash_sector_erase_checked()) {
				print_string("Flash controller timeout while clearing rejected update.\n");
				return;
			}
			dest += 0x1000;
		}
	} else {
		print_string("no update image found.\n");
	}
}
