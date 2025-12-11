#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <fcntl.h>
#include <semaphore.h>
#include <errno.h>

#define BUF_CHUNK 1024
#define SHM_SIZE 4096 // Размер разделяемой памяти
#define SHM_NAME1 "/shm_child1"
#define SHM_NAME2 "/shm_child2"
#define SEM_PARENT1 "/sem_parent1" // Семафор: родитель -> child1
#define SEM_CHILD1 "/sem_child1"   // Семафор: child1 -> родитель
#define SEM_PARENT2 "/sem_parent2" // Семафор: родитель -> child2
#define SEM_CHILD2 "/sem_child2"   // Семафор: child2 -> родитель

typedef struct
{
    int finished;  // Флаг завершения (1 = больше нет данных)
    size_t length; // Длина строки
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

/* read_line_from_fd: читает из fd до '\n' (включительно) или до EOF */
static ssize_t read_line_from_fd(int fd, char **out)
{
    size_t cap = BUF_CHUNK;
    size_t len = 0;
    char *buf = malloc(cap);
    if (!buf)
        return -1;
    char tmp[BUF_CHUNK];

    while (1)
    {
        ssize_t r = read(fd, tmp, sizeof(tmp));
        if (r < 0)
        {
            if (errno == EINTR)
                continue;
            free(buf);
            return -1;
        }
        else if (r == 0)
        {
            if (len == 0)
            {
                free(buf);
                *out = NULL;
                return 0;
            }
            *out = buf;
            return (ssize_t)len;
        }
        else
        {
            for (ssize_t i = 0; i < r; ++i)
            {
                if (len + 1 >= cap)
                {
                    cap *= 2;
                    char *nb = realloc(buf, cap);
                    if (!nb)
                    {
                        free(buf);
                        return -1;
                    }
                    buf = nb;
                }
                buf[len++] = tmp[i];
                if (tmp[i] == '\n')
                {
                    *out = buf;
                    return (ssize_t)len;
                }
            }
        }
    }
}

static void error_exit(const char *msg)
{
    eprint(msg);
    eprint(": ");
    char errnum[32];
    int n = errno;
    int i = 0;
    if (n == 0)
    {
        errnum[i++] = '0';
    }
    else
    {
        char temp[32];
        int j = 0;
        while (n > 0)
        {
            temp[j++] = '0' + (n % 10);
            n /= 10;
        }
        while (j > 0)
        {
            errnum[i++] = temp[--j];
        }
    }
    errnum[i] = '\0';
    eprint(errnum);
    eprint("\n");
    exit(EXIT_FAILURE);
}

static void cleanup_resources(void)
{
    // Очистка семафоров
    sem_unlink(SEM_PARENT1);
    sem_unlink(SEM_CHILD1);
    sem_unlink(SEM_PARENT2);
    sem_unlink(SEM_CHILD2);
    // Очистка shared memory
    shm_unlink(SHM_NAME1);
    shm_unlink(SHM_NAME2);
}

int main(int argc, char *argv[])
{
    (void)argc;
    (void)argv;

    // Читаем имена файлов из stdin (первые две строки)
    write_all(1, "Enter output file name for child1 (odd lines): ", 48);
    char *file1 = NULL;
    ssize_t len1 = read_line_from_fd(0, &file1);
    if (len1 <= 0 || !file1)
    {
        eprint("Error: failed to read filename for child1\n");
        exit(EXIT_FAILURE);
    }
    // Убираем \n в конце
    if (file1[len1 - 1] == '\n')
        file1[len1 - 1] = '\0';

    write_all(1, "Enter output file name for child2 (even lines): ", 49);
    char *file2 = NULL;
    ssize_t len2 = read_line_from_fd(0, &file2);
    if (len2 <= 0 || !file2)
    {
        eprint("Error: failed to read filename for child2\n");
        free(file1);
        exit(EXIT_FAILURE);
    }
    // Убираем \n в конце
    if (file2[len2 - 1] == '\n')
        file2[len2 - 1] = '\0';

    // Очищаем предыдущие ресурсы (если остались)
    cleanup_resources();

    // Создаем семафоры
    sem_t *sem_parent1 = sem_open(SEM_PARENT1, O_CREAT | O_EXCL, 0644, 0);
    sem_t *sem_child1 = sem_open(SEM_CHILD1, O_CREAT | O_EXCL, 0644, 0);
    sem_t *sem_parent2 = sem_open(SEM_PARENT2, O_CREAT | O_EXCL, 0644, 0);
    sem_t *sem_child2 = sem_open(SEM_CHILD2, O_CREAT | O_EXCL, 0644, 0);

    if (sem_parent1 == SEM_FAILED || sem_child1 == SEM_FAILED ||
        sem_parent2 == SEM_FAILED || sem_child2 == SEM_FAILED)
    {
        error_exit("sem_open failed");
    }

    // Создаем shared memory для child1
    int shm_fd1 = shm_open(SHM_NAME1, O_CREAT | O_RDWR, 0644);
    if (shm_fd1 < 0)
        error_exit("shm_open 1 failed");
    if (ftruncate(shm_fd1, SHM_SIZE) < 0)
        error_exit("ftruncate 1 failed");

    SharedData *shm1 = mmap(NULL, SHM_SIZE, PROT_READ | PROT_WRITE,
                            MAP_SHARED, shm_fd1, 0);

    // mmap(NULL, SHM_SIZE, PROT_READ | PROT_WRITE, MAP_SHARED, shm_fd1, 0) — отображает объект разделяемой памяти в адресное пространство процесса.

    // NULL — ОС выберет адрес.

    // PROT_READ | PROT_WRITE — разрешаем чтение и запись

    // MAP_SHARED — изменения видны другим процессам, которые отобразили тот же объект
    // shm_fd1 — дескриптор shm_open.

    // 0 — смещение внутри объекта

    // Возвращаемое значение приводится к SharedData *. Если MAP_FAILED — ошибка

    if (shm1 == MAP_FAILED)
        error_exit("mmap 1 failed");

    // Создаем shared memory для child2
    int shm_fd2 = shm_open(SHM_NAME2, O_CREAT | O_RDWR, 0644);
    if (shm_fd2 < 0)
        error_exit("shm_open 2 failed");
    if (ftruncate(shm_fd2, SHM_SIZE) < 0)
        error_exit("ftruncate 2 failed");

    SharedData *shm2 = mmap(NULL, SHM_SIZE, PROT_READ | PROT_WRITE,
                            MAP_SHARED, shm_fd2, 0); // NULL - адресс (система сама решит где разместить)
    if (shm2 == MAP_FAILED)
        error_exit("mmap 2 failed");

    // Инициализируем shared memory
    shm1->finished = 0;
    shm1->length = 0;
    shm2->finished = 0;
    shm2->length = 0;

    // Создаем дочерний процесс 1
    pid_t pid1 = fork();
    if (pid1 < 0)
        error_exit("fork child1 failed");

    if (pid1 == 0)
    {
        // Дочерний процесс 1
        execl("./child1", "child1", file1, NULL); // NULL - конец списка аргументов
        error_exit("execl child1 failed");
    }

    // Создаем дочерний процесс 2
    pid_t pid2 = fork();
    if (pid2 < 0)
        error_exit("fork child2 failed");

    if (pid2 == 0)
    {
        // Дочерний процесс 2
        execl("./child2", "child2", file2, NULL);
        error_exit("execl child2 failed");
    }

    // Родительский процесс
    write_all(1, "Enter lines (Ctrl+D to finish):\n", 33);

    char *line = NULL;
    ssize_t read_len;
    int line_no = 0;

    while ((read_len = read_line_from_fd(0, &line)) > 0)
    {
        line_no++;

        if (line_no % 2 == 1)
        {
            // Нечётная строка -> child1
            if ((size_t)read_len >= sizeof(shm1->data))
            {
                eprint("Warning: line too long, truncating\n");
                read_len = sizeof(shm1->data) - 1;
            }

            memcpy(shm1->data, line, read_len);
            shm1->data[read_len] = '\0';
            shm1->length = read_len;
            shm1->finished = 0;

            // Сигнализируем child1 о наличии данных
            sem_post(sem_parent1);

            // Ждем, пока child1 обработает данные
            sem_wait(sem_child1);
        }
        else
        {
            // Чётная строка -> child2
            if ((size_t)read_len >= sizeof(shm2->data))
            {
                eprint("Warning: line too long, truncating\n");
                read_len = sizeof(shm2->data) - 1;
            }

            memcpy(shm2->data, line, read_len);
            shm2->data[read_len] = '\0';
            shm2->length = read_len;
            shm2->finished = 0;

            // Сигнализируем child2 о наличии данных
            sem_post(sem_parent2);

            // Ждем, пока child2 обработает данные
            sem_wait(sem_child2);
        }
    }

    free(line);

    // Сигнализируем дочерним процессам о завершении
    shm1->finished = 1;
    sem_post(sem_parent1);

    shm2->finished = 1;
    sem_post(sem_parent2);

    // Ждем завершения дочерних процессов
    int status1, status2;
    waitpid(pid1, &status1, 0);
    waitpid(pid2, &status2, 0);

    if (WIFEXITED(status1) && WEXITSTATUS(status1) != 0)
    {
        eprint("child1 exited with error\n");
    }
    if (WIFEXITED(status2) && WEXITSTATUS(status2) != 0)
    {
        eprint("child2 exited with error\n");
    }

    // Освобождаем ресурсы
    munmap(shm1, SHM_SIZE);
    munmap(shm2, SHM_SIZE);
    close(shm_fd1);
    close(shm_fd2);

    sem_close(sem_parent1);
    sem_close(sem_child1);
    sem_close(sem_parent2);
    sem_close(sem_child2);

    cleanup_resources();

    // Освобождаем выделенную память для имен файлов
    free(file1);
    free(file2);

    write_all(1, "Parent process finished.\n", 25);
    return 0;
}
