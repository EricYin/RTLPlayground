#ifndef IMAGE_IO_H
#define IMAGE_IO_H

#include <errno.h>
#include <fcntl.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

/* An in-place update must finish writing before it replaces the input. */
static int write_image(const char *path, const char *data, size_t len, bool replace)
{
	char *temp = NULL;
	int fd;

	if (replace) {
		temp = malloc(strlen(path) + sizeof(".XXXXXX"));
		if (!temp) {
			perror("malloc");
			return -1;
		}
		sprintf(temp, "%s.XXXXXX", path);
		fd = mkstemp(temp);
	} else {
		fd = creat(path, 0660);
	}
	if (fd < 0) {
		perror(path);
		free(temp);
		return -1;
	}

	while (len) {
		ssize_t n = write(fd, data, len);
		if (n < 0 && errno == EINTR)
			continue;
		if (n <= 0) {
			if (!n)
				errno = EIO;
			perror(path);
			close(fd);
			goto fail;
		}
		data += n;
		len -= n;
	}
	if (close(fd) < 0 || (temp && rename(temp, path) < 0)) {
		perror(path);
		goto fail;
	}
	free(temp);
	return 0;

fail:
	if (temp)
		unlink(temp);
	free(temp);
	return -1;
}

#endif
