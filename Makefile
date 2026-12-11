# Makefile for Lab 15 - Bank server and client
CC     = gcc
CFLAGS = -Wall -Wextra -Werror -g -pthread
LIBS   = -lrt

all: bank client

bank: Bank.c
	$(CC) $(CFLAGS) -o bank Bank.c $(LIBS)

client: Client.c
	$(CC) $(CFLAGS) -o client Client.c

clean:
	rm -f bank client *.o *.log
	