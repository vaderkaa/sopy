override CFLAGS=-std=c17 -Wall -Wextra -Wshadow -Wvla -Wno-unused-parameter -Wno-unused-const-variable -g -O0 -fsanitize=address,undefined

ifdef CI
override CFLAGS=-std=c17 -Wall -Wextra -Wshadow -Wvla -Werror -Wno-unused-parameter -Wno-unused-const-variable
endif

NAME1=perf_test
NAME2=deadlock_test


.PHONY: clean all

all: ${NAME1} ${NAME2}

${NAME1}: ${NAME1}.c
	$(CC) $(CFLAGS) -o ${NAME1} ${NAME1}.c

${NAME2}: ${NAME2}.c
	$(CC) $(CFLAGS) -o ${NAME2} ${NAME2}.c

clean:
	rm -f ${NAME1} ${NAME2}
