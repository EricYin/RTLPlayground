/*
 * Calculator for the CRC16 as described in AN27 by Dallas Semiconductor
 * http://www.microshadow.com/files/files8051/app27.pdf
 * The implementation in C is based on the code given in
 * https://carta.tech/man-pages/man3/_crc_ibutton_update.3avr.html
 * The polynomial of the CRC is 0xa001: x^16 + x^15 + x^2 + 1
 */

#include "stdio.h"
#include "stdint.h"
#include "errno.h"
#include "inttypes.h"
#include "stdbool.h"
#include "argp.h"
#include "string.h"
#include "fcntl.h"
#include "stdlib.h"
#include "unistd.h"


// Allocate the input size plus space for an appended CRC.
char *buffer;

struct arguments {
	char *input_file;
	char *output_file;
	bool update;
	bool verify;
};

const char *argp_program_version = "crc_calculator 0.1";
const char *argp_program_bug_address = "https://github.com/logicog/RTLPlayground/issues";
static char doc[] = "Calculate (and optionally update) the CRC of an image";
static char args_doc[] = "crc_calculator [options] INPUT_IMAGE";
static struct argp_option options[] = {
    { "output", 'o', "FILE", 0, "Output image file name instead of overwriting input image"},
    { "update", 'u', 0, OPTION_ARG_OPTIONAL, "Update the image with the CRC"},
    { "verify", 'v', 0, OPTION_ARG_OPTIONAL, "Verify the CRC of the file"},
    { 0 }
};


uint16_t crc16_update(uint16_t crc, uint8_t a)
{
    crc ^= a;
    for (int i = 0; i < 8; ++i)
	    crc = crc & 1 ? (crc >> 1) ^ 0xA001 : crc >> 1;

    return crc;
}


static error_t parse_opt(int key, char *arg, struct argp_state *state)
{
	struct arguments *arguments = state->input;
	switch (key) {
	case 'u':
		arguments->update = true;
		break;
	case 'v':
		arguments->verify = true;
		break;
	case 'o':
		arguments->output_file = arg;
		break;
	default:
		return ARGP_ERR_UNKNOWN;
    }
    return 0;
}


static struct argp argp = {
	options, parse_opt, args_doc, doc, 0, 0, 0
};


static int write_all(int fd, const char *data, size_t length)
{
	size_t done = 0;
	while (done < length) {
		ssize_t written = write(fd, data + done, length - done);
		if (written < 0) {
			if (errno == EINTR)
				continue;
			return -1;
		}
		if (!written) {
			errno = EIO;
			return -1;
		}
		done += (size_t)written;
	}
	return 0;
}


int main(int argc, char **argv)
{
	struct arguments arguments = {0};
	int arg_index;
	char tmpfilename[] = "crc_XXXXXX";
	uint16_t crc = 0;
	int outptr;
	size_t range;

	argp_parse(&argp, argc, argv, 0, &arg_index, &arguments);
	if (arg_index >= argc) {
		fprintf(stderr, "An input image is required\n");
		return 5;
	}

	FILE *inptr = fopen(argv[arg_index], "rb");
	if (!inptr) {
		perror(argv[arg_index]);
		return 5;
	}
	long input_size = fseek(inptr, 0L, SEEK_END) ? -1 : ftell(inptr);
	if (input_size <= 0 || (uintmax_t)input_size > SIZE_MAX - 2) {
		fprintf(stderr, "Input file size is invalid or too large\n");
		fclose(inptr);
		return 5;
	}
	size_t filesize = (size_t)input_size;
	if (arguments.update && filesize < 2) {
		fprintf(stderr, "Input file is too short to contain CRC bytes\n");
		fclose(inptr);
		return 5;
	}
	rewind(inptr);
	buffer = calloc(1, filesize + 2);
	if (!buffer) {
		perror("Cannot allocate image buffer");
		fclose(inptr);
		return 5;
	}

	size_t bytes_read = fread(buffer, 1, filesize, inptr);
	int read_error = ferror(inptr);
	fclose(inptr);
	if (bytes_read != filesize || read_error) {
		fprintf(stderr, "Error reading input file\n");
		free(buffer);
		return 5;
	}

	printf("Input file size: %zu\n", filesize);
	range = filesize;
	if (!arguments.verify) {
		if (arguments.update)
			range -= 2;
		else if (arguments.output_file)
			filesize += 2;
	}

	for (size_t i = 0; i < range; i++)
		crc = crc16_update(crc, (uint8_t)buffer[i]);

	printf("CRC16 is: 0x%04x\n", crc);
	if (arguments.verify) {
		bool valid = crc == 0xb001;
		puts(valid ? "Checksum OK" : "Checksum Incorrect");
		free(buffer);
		return valid ? 0 : 5;
	}

	if (arguments.update || arguments.output_file) {
		crc ^= 0xffff;
		printf("Setting CRC bytes at position: 0x%zx to CRC 1s complement 0x%04x\n",
		       range, crc);
		buffer[range] = (char)crc;
		buffer[range + 1] = (char)(crc >> 8);

		if (arguments.update)
			outptr = mkstemp(tmpfilename);
		else
			outptr = creat(arguments.output_file, S_IRUSR | S_IWUSR | S_IRGRP | S_IWGRP);
		if (outptr < 0) {
			perror("Cannot open output file");
			free(buffer);
			return 5;
		}
		if (write_all(outptr, buffer, filesize) < 0) {
			perror("write");
			close(outptr);
			if (arguments.update)
				unlink(tmpfilename);
			free(buffer);
			return 5;
		}
		if (close(outptr) < 0) {
			perror("close");
			if (arguments.update)
				unlink(tmpfilename);
			free(buffer);
			return 5;
		}
		if (arguments.update && rename(tmpfilename, argv[arg_index]) < 0) {
			perror("rename");
			unlink(tmpfilename);
			free(buffer);
			return 5;
		}
	}

	free(buffer);
	return 0;
}
