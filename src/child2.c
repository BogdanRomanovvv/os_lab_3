/* child2.c - Лабораторная работа №3
   Дочерний процесс 2 с использованием file mapping

   - Читает данные из shared memory
   - Инвертирует строки
   - Записывает результат в stdout и в файл child2.txt
*/

#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/mman.h>
#include <fcntl.h>
#include <semaphore.h>
#include <errno.h>

#define SHM_SIZE 4096
#define SHM_NAME2 "/shm_child2"
#define SEM_PARENT2 "/sem_parent2"
#define SEM_CHILD2 "/sem_child2"

typedef struct
{
    int finished;
    size_t length;
    char data[SHM_SIZE - sizeof(int) - sizeof(size_t)];
} SharedData;

/* write_all: безопасная обёртка для write */
static ssize_t write_all(int fd, const void *buf, size_t count)
{
    const char *p = buf;
    size_t left = count;
    while (left > 0)
    {
        ssize_t w = write(fd, p, left);
        if (w < 0)
        {
            if (errno == EINTR)
                continue;
            return -1;
        }
        left -= (size_t)w;
        p += w;
    }
    return (ssize_t)count;
}

/* eprint: вывод ошибки в stderr через write */
static void eprint(const char *s)
{
    if (s)
        write_all(2, s, strlen(s));
}

static void error_exit(const char *msg)
{
    eprint(msg);
    eprint("\n");
    exit(EXIT_FAILURE);
}

static void reverse_str(char *s, size_t len)
{
    if (len <= 0)
        return;

    size_t i = 0, j = len - 1;
    int has_nl = 0;

    // Проверяем, есть ли перенос строки в конце
    if (s[j] == '\n')
    {
        has_nl = 1;
        j--;
    }

    // Инвертируем строку (без переноса строки)
    while (i < j)
    {
        char t = s[i];
        s[i] = s[j];
        s[j] = t;
        i++;
        j--;
    }

    // Восстанавливаем перенос строки
    if (has_nl)
    {
        s[len - 1] = '\n';
    }
}

int main(int argc, char *argv[])
{
    // Проверяем аргументы
    if (argc != 2)
    {
        eprint("Usage: ");
        eprint(argv[0]);
        eprint(" <output_file>\n");
        exit(EXIT_FAILURE);
    }

    const char *output_file = argv[1];

    // Открываем семафоры
    sem_t *sem_parent = sem_open(SEM_PARENT2, 0);
    sem_t *sem_child = sem_open(SEM_CHILD2, 0);

    if (sem_parent == SEM_FAILED || sem_child == SEM_FAILED)
    {
        error_exit("child2: sem_open failed");
    }

    // Открываем shared memory
    int shm_fd = shm_open(SHM_NAME2, O_RDWR, 0644);
    if (shm_fd < 0)
        error_exit("child2: shm_open failed");

    SharedData *shm = mmap(NULL, SHM_SIZE, PROT_READ | PROT_WRITE,
                           MAP_SHARED, shm_fd, 0);
    if (shm == MAP_FAILED)
        error_exit("child2: mmap failed");

    // Открываем выходной файл
    int outfile = open(output_file, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (outfile < 0)
    {
        eprint("child2: open failed\n");
        outfile = -1; // Продолжаем работу без файла
    }

    // Основной цикл обработки данных
    while (1)
    {
        // Ждем сигнала от родителя
        sem_wait(sem_parent);

        // Проверяем флаг завершения
        if (shm->finished)
        {
            break;
        }

        // Обрабатываем данные
        if (shm->length > 0)
        {
            // Копируем данные в локальный буфер
            char buffer[SHM_SIZE];
            memcpy(buffer, shm->data, shm->length);
            buffer[shm->length] = '\0';

            // Инвертируем строку
            reverse_str(buffer, shm->length);

            // Выводим в stdout
            write_all(1, buffer, shm->length);

            // Записываем в файл
            if (outfile >= 0)
            {
                write_all(outfile, buffer, shm->length);
            }
        }

        // Сигнализируем родителю об окончании обработки
        sem_post(sem_child);
    }

    // Очистка ресурсов
    if (outfile >= 0)
    {
        close(outfile);
    }

    munmap(shm, SHM_SIZE);
    close(shm_fd);

    sem_close(sem_parent);
    sem_close(sem_child);

    return 0;
}
