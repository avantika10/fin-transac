.PHONY: all clean run

all: pipeline

pipeline: pipeline.o processing.o
	gcc -Wall -Wextra -Werror -std=c99 -o pipeline pipeline.o processing.o

pipeline.o: pipeline.c processing.h
	gcc -Wall -Wextra -Werror -std=c99 -c pipeline.c

processing.o: processing.c processing.h
	gcc -Wall -Wextra -Werror -std=c99 -c processing.c

clean:
	rm -f *.o pipeline

run:
	./pipeline transactions_test.txt