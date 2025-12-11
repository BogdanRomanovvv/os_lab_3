# Makefile для лабораторной работы №3
# Компиляция программы с использованием file mapping

CC = gcc
CFLAGS = -Wall -Wextra -std=c11 -D_GNU_SOURCE
LDFLAGS = -lrt -lpthread

# Исполняемые файлы
TARGETS = parent child1 child2

# Объектные файлы
OBJS = parent.o child1.o child2.o

all: $(TARGETS)

parent: parent.c
	$(CC) $(CFLAGS) -o $@ $< $(LDFLAGS)

child1: child1.c
	$(CC) $(CFLAGS) -o $@ $< $(LDFLAGS)

child2: child2.c
	$(CC) $(CFLAGS) -o $@ $< $(LDFLAGS)

clean:
	rm -f $(TARGETS) $(OBJS) *.txt

# Очистка shared memory и семафоров (если остались после аварийного завершения)
cleanup:
	rm -f /dev/shm/sem.sem_parent1 /dev/shm/sem.sem_child1
	rm -f /dev/shm/sem.sem_parent2 /dev/shm/sem.sem_child2
	rm -f /dev/shm/shm_child1 /dev/shm/shm_child2

.PHONY: all clean cleanup
