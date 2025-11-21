CC = gcc
CFLAGS = -Wall -g

TARGET = PereiraA-clienteFTP

SRCS = PereiraA-clienteFTP.c connectTCP.c connectsock.c errexit.c

OBJS = $(SRCS:.c=.o)

all: $(TARGET)

$(TARGET): $(OBJS)
	$(CC) $(CFLAGS) -o $(TARGET) $(OBJS)

%.o: %.c
	$(CC) $(CFLAGS) -c $< -o $@

clean:
	rm -f $(OBJS) $(TARGET)
