CC=gcc
CFLAGS=-std=gnu99 -Wall -fsanitize=address,undefined
LDFLAGS=-fsanitize=address,undefined
LDLIBS=-lpthread
TARGET=t3_signal

all: $(TARGET)

$(TARGET): $(TARGET).c   
	$(CC) $(CFLAGS) $(LDFLAGS) -o $(TARGET) $(TARGET).c $(LDLIBS)

.PHONY: clean all

clean:
	rm -f $(TARGET)