#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>
#include <time.h>

#define FIFO_NAME "/tmp/log_fifo"
#define LOG_FILE "sincronizacion.log"
#define BUFFER_SIZE 512

void obtener_fecha_hora(char *buffer, size_t max_len) {
    time_t t = time(NULL);
    struct tm *tm_info = localtime(&t);
    strftime(buffer, max_len, "%Y-%m-%d %H:%M:%S", tm_info);
}

int main() {
    char buffer[BUFFER_SIZE];
    char timestamp[30];
    int fifo_fd;

    // 1. Crear el FIFO si no existe
    mkfifo(FIFO_NAME, 0666);

    printf("[Logger] Iniciado. Esperando mensajes en %s...\n", FIFO_NAME);

    // Abrir el archivo de logs en modo "append" (añadir al final)
    FILE *log_fp = fopen(LOG_FILE, "a");
    if (log_fp == NULL) {
        perror("Error al abrir el archivo de log");
        exit(1);
    }

    // 2. Bucle infinito para escuchar el FIFO
    while (1) {
        // Abrir el FIFO para lectura (bloqueante hasta que alguien escriba)
        fifo_fd = open(FIFO_NAME, O_RDONLY);
        if (fifo_fd < 0) {
            perror("Error al abrir el FIFO");
            break;
        }

        // Leer datos del FIFO
        ssize_t bytes_leidos;
        while ((bytes_leidos = read(fifo_fd, buffer, sizeof(buffer) - 1)) > 0) {
            buffer[bytes_leidos] = '\0'; // Asegurar fin de cadena
            
            // Eliminar salto de línea si viene en el mensaje
            buffer[strcspn(buffer, "\n")] = 0;

            // Obtener fecha y hora actual
            obtener_fecha_hora(timestamp, sizeof(timestamp));

            // Escribir en el archivo de log y en la consola para depurar
            fprintf(log_fp, "[%s] %s\n", timestamp, buffer);
            fflush(log_fp);
            printf("[Logger Registrado] [%s] %s\n", timestamp, buffer);
        }

        close(fifo_fd);
    }

    fclose(log_fp);
    return 0;
}
