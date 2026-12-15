override CFLAGS=-Wall -Wextra -fanalyzer -g -O0 -fsanitize=address,undefined

ifdef CI
override CFLAGS=-Wall -Wextra -Werror
endif

.PHONY: clean all

all: sop-vp-1-2 sop-vp-3 sop-vp-4

sop-vp-1-2: sop-vp-1-2.c video-player.h
	gcc $(CFLAGS) -o sop-vp-1-2 sop-vp-1-2.c

sop-vp-3: sop-vp-3.c video-player.h
	gcc $(CFLAGS) -o sop-vp-3 sop-vp-3.c

sop-vp-4: sop-vp-4.c video-player.h
	gcc $(CFLAGS) -o sop-vp-4 sop-vp-4.c

clean:
	rm -f sop-vp-1-2 sop-vp-3 sop-vp-4