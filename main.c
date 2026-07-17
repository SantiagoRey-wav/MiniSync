#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <dirent.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <semaphore.h>
#include "worker.h"

#define SHM_NAME "/sync_stats_shm"
#define SEM_NAME "/sync_stats_sem"
#define FIFO_NAME "/tmp/log_fifo"

// Historial en memoria de los archivos escaneados anteriormente
ArchivoMetadata historial_archivos[MAX_FILES];
int total_historial = 0;

// Función de copiado manual usando open/read/write
int copiarArchivo(const char *origen, const char *destino) {
    int fd_origen = open(origen, O_RDONLY);
    if (fd_origen < 0) return -1;

    // Asegurar que la subcarpeta de destino exista
    char dir_destino[MAX_PATH];
    strncpy(dir_destino, destino, MAX_PATH);
    char *ultimo_slash = strrchr(dir_destino, '/');
    if (ultimo_slash != NULL) {
        *ultimo_slash = '\0';
        mkdir(dir_destino, 0755);
    }

    int fd_destino = open(destino, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd_destino < 0) {
        close(fd_origen);
        return -1;
    }

    char buffer[4096];
    ssize_t bytes_leidos, bytes_escritos;
    int total_bytes = 0;

    while ((bytes_leidos = read(fd_origen, buffer, sizeof(buffer))) > 0) {
        bytes_escritos = write(fd_destino, buffer, bytes_leidos);
        if (bytes_escritos != bytes_leidos) {
            close(fd_origen);
            close(fd_destino);
            return -1;
        }
        total_bytes += bytes_escritos;
    }

    close(fd_origen);
    close(fd_destino);
    return total_bytes;
}

// Escaneo recursivo para llenar listas
void escanearDirectorio(const char *ruta_dir, ArchivoMetadata *lista, int *contador) {
    DIR *dir = opendir(ruta_dir);
    if (dir == NULL) return;

    struct dirent *entrada;
    struct stat info;
    char ruta_completa[MAX_PATH];

    while ((entrada = readdir(dir)) != NULL) {
        if (strcmp(entrada->d_name, ".") == 0 || strcmp(entrada->d_name, "..") == 0) {
            continue;
        }

        snprintf(ruta_completa, sizeof(ruta_completa), "%s/%s", ruta_dir, entrada->d_name);

        if (lstat(ruta_completa, &info) < 0) continue;

        if (S_ISDIR(info.st_mode)) {
            escanearDirectorio(ruta_completa, lista, contador);
        } else if (S_ISREG(info.st_mode)) {
            if (*contador < MAX_FILES) {
                strncpy(lista[*contador].ruta, ruta_completa, MAX_PATH);
                lista[*contador].inode = info.st_ino;
                lista[*contador].tamano = info.st_size;
                lista[*contador].permisos = info.st_mode;
                lista[*contador].mtime = info.st_mtime;
                (*contador)++;
            }
        }
    }
    closedir(dir);
}

// Lógica de ejecución de cada Worker
void ejecutarWorker(int id, int pipe_lectura, struct stats *compartidas, sem_t *semaforo) {
    char ruta_archivo[MAX_PATH];
    char log_msg[512];

    while (1) {
        ssize_t bytes_leidos = read(pipe_lectura, ruta_archivo, sizeof(ruta_archivo));
        if (bytes_leidos <= 0) break;

        if (strcmp(ruta_archivo, "FIN") == 0) {
            continue; // El Worker se queda esperando en el próximo ciclo
        }

        char ruta_destino[MAX_PATH];
        snprintf(ruta_destino, sizeof(ruta_destino), "backup/%s", ruta_archivo + 7); // Salta "origen/"

        int bytes_copiados = copiarArchivo(ruta_archivo, ruta_destino);

        sem_wait(semaforo);
        if (bytes_copiados >= 0) {
            compartidas->archivos_copiados++;
            compartidas->bytes_copiados += bytes_copiados;
        } else {
            compartidas->errores++;
        }
        sem_post(semaforo);

        int fifo_fd = open(FIFO_NAME, O_WRONLY | O_NONBLOCK);
        if (fifo_fd >= 0) {
            if (bytes_copiados >= 0) {
                snprintf(log_msg, sizeof(log_msg), "Worker %d copio exitosamente: %s", id, ruta_archivo);
            } else {
                snprintf(log_msg, sizeof(log_msg), "Worker %d fallo al copiar: %s", id, ruta_archivo);
            }
            write(fifo_fd, log_msg, strlen(log_msg));
            close(fifo_fd);
        }
    }
    close(pipe_lectura);
    exit(0);
}

// Convierte el proceso en un Daemon (Demonio)
void convertirEnDemonio() {
    pid_t pid = fork();
    if (pid < 0) exit(EXIT_FAILURE);
    if (pid > 0) exit(EXIT_SUCCESS); // El padre termina

    if (setsid() < 0) exit(EXIT_FAILURE); // Nueva sesión y grupo de procesos

    pid = fork();
    if (pid < 0) exit(EXIT_FAILURE);
    if (pid > 0) exit(EXIT_SUCCESS); // El segundo padre termina

    umask(0);
    chdir("."); // Nos quedamos en la carpeta de ejecución local para trabajar rutas relativas

    // Cerrar descriptores de archivo estándar (redirigir a NULL)
    close(STDIN_FILENO);
    close(STDOUT_FILENO);
    close(STDERR_FILENO);
}

int main() {
    // 1. Convertir en Demonio (Se ejecutará en segundo plano)
    convertirEnDemonio();

    // 2. Inicializar recursos IPC
    int shm_fd = shm_open(SHM_NAME, O_CREAT | O_RDWR, 0666);
    ftruncate(shm_fd, sizeof(struct stats));
    struct stats *estadisticas = (struct stats *)mmap(NULL, sizeof(struct stats), PROT_READ | PROT_WRITE, MAP_SHARED, shm_fd, 0);
    
    estadisticas->archivos_copiados = 0;
    estadisticas->bytes_copiados = 0;
    estadisticas->errores = 0;

    sem_t *semaforo = sem_open(SEM_NAME, O_CREAT, 0666, 1);

    int pipe_w1[2];
    int pipe_w2[2];
    if (pipe(pipe_w1) < 0 || pipe(pipe_w2) < 0) {
        exit(EXIT_FAILURE);
    }

    // 3. Crear Workers
    pid_t pid_w1 = fork();
    if (pid_w1 == 0) {
        close(pipe_w1[1]); close(pipe_w2[0]); close(pipe_w2[1]);
        ejecutarWorker(1, pipe_w1[0], estadisticas, semaforo);
    }

    pid_t pid_w2 = fork();
    if (pid_w2 == 0) {
        close(pipe_w2[1]); close(pipe_w1[0]); close(pipe_w1[1]);
        ejecutarWorker(2, pipe_w2[0], estadisticas, semaforo);
    }

    close(pipe_w1[0]);
    close(pipe_w2[0]);

    // Enviar un mensaje de inicio de monitoreo al Logger
    int fifo_fd = open(FIFO_NAME, O_WRONLY | O_NONBLOCK);
    if (fifo_fd >= 0) {
        char init_msg[] = "Monitor Daemon iniciado de fondo (Intervalo: 5s)";
        write(fifo_fd, init_msg, strlen(init_msg));
        close(fifo_fd);
    }

    // 4. Bucle infinito de sincronización incremental cada 5 segundos
    while (1) {
        ArchivoMetadata escaneo_actual[MAX_FILES];
        int total_actual = 0;
        escanearDirectorio("origen", escaneo_actual, &total_actual);

        int asignaciones = 0;

        for (int i = 0; i < total_actual; i++) {
            int existe = 0;
            int modificado = 0;

            // Buscar si el archivo ya estaba en el historial del Monitor
            for (int j = 0; j < total_historial; j++) {
                if (strcmp(escaneo_actual[i].ruta, historial_archivos[j].ruta) == 0) {
                    existe = 1;
                    // Sincronización Incremental: Comprobar cambios en tamaño o mtime (Modificación)
                    if (escaneo_actual[i].tamano != historial_archivos[j].tamano || 
                        escaneo_actual[i].mtime != historial_archivos[j].mtime) {
                        modificado = 1;
                        historial_archivos[j] = escaneo_actual[i]; // Actualizar historial
                    }
                    break;
                }
            }

            // Si es un archivo nuevo o fue modificado, enviarlo a los workers de forma balanceada
            if (!existe || modificado) {
                if (!existe && total_historial < MAX_FILES) {
                    historial_archivos[total_historial] = escaneo_actual[i];
                    total_historial++;
                }

                if (asignaciones % 2 == 0) {
                    write(pipe_w1[1], escaneo_actual[i].ruta, MAX_PATH);
                } else {
                    write(pipe_w2[1], escaneo_actual[i].ruta, MAX_PATH);
                }
                asignaciones++;
            }
        }

        // Informar el final de este ciclo de trabajo temporal a los workers
        if (asignaciones > 0) {
            write(pipe_w1[1], "FIN", MAX_PATH);
            write(pipe_w2[1], "FIN", MAX_PATH);
        }

        // Dormir por 5 segundos antes de volver a escanear
        sleep(5);
    }

    // Limpieza de recursos (Inalcanzable de forma normal, pero buena práctica)
    close(pipe_w1[1]);
    close(pipe_w2[1]);
    munmap(estadisticas, sizeof(struct stats));
    close(shm_fd);
    shm_unlink(SHM_NAME);
    sem_close(semaforo);
    sem_unlink(SEM_NAME);

    return 0;
}
