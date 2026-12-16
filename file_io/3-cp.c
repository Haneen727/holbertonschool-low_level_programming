#include "main.h"
#include <stdio.h>

/**
 * close_fd - closes a file descriptor
 * @fd: the file descriptor
 *
 * Return: nothing
 */
void close_fd(int fd)
{
	if (close(fd) == -1)
	{
		dprintf(STDERR_FILENO, "Error: Can't close fd %d\n", fd);
		exit(100);
	}
}

/**
 * main - copies the content of a file to another file
 * @ac: the number of arguments
 * @av: the arguments
 *
 * Return: Always 0.
 */
int main(int ac, char **av)
{
	int from, to;
	ssize_t r;
	char buf[1024];

	if (ac != 3)
	{
		dprintf(STDERR_FILENO, "Usage: cp file_from file_to\n");
		exit(97);
	}
	from = open(av[1], O_RDONLY);
	r = read(from, buf, 1024);
	if (from == -1 || r == -1)
	{
		dprintf(STDERR_FILENO, "Error: Can't read from file %s\n", av[1]);
		exit(98);
	}
	to = open(av[2], O_WRONLY | O_CREAT | O_TRUNC, 0664);
	while (r > 0)
	{
		if (to == -1 || write(to, buf, r) != r)
			break;
		r = read(from, buf, 1024);
	}
	if (r == -1)
	{
		dprintf(STDERR_FILENO, "Error: Can't read from file %s\n", av[1]);
		exit(98);
	}
	if (to == -1 || r > 0)
	{
		dprintf(STDERR_FILENO, "Error: Can't write to %s\n", av[2]);
		exit(99);
	}
	close_fd(from);
	close_fd(to);
	return (0);
}
