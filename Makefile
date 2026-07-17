CC = gcc
CFLAGS = -Wall -Wextra -D_GNU_SOURCE
LIBS = -lrt -pthread

all:	 logger main

logger: logger.c
	$(CC) $(CFLAGS) logger.c -o logger

main: main.c worker.h
	$(CC) $(CFLAGS) main.c -o main $(LIBS)

clean:
		rm -f logger main sincronizacion.log /tmp/log_fifo
	rm -rf backup/*
