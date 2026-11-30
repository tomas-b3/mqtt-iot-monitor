CC     = gcc
CFLAGS = -std=gnu11 -Wall -Wextra -Werror -O2
LIBS   = -lmosquitto -lcjson -lm
TARGET = iot_monitor

all: $(TARGET)

$(TARGET): main.c
	$(CC) $(CFLAGS) -o $(TARGET) main.c $(LIBS)

clean:
	rm -f $(TARGET)

.PHONY: all clean