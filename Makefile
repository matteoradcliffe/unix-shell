CC=gcc
CFLAGS=-Wall -Wextra

my_shell: my_shell.c
	$(CC) $(CFLAGS) my_shell.c -o my_shell

clean:
	rm -f my_shell
