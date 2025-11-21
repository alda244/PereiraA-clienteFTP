#include <sys/types.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <netdb.h>
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <errno.h>
#include <unistd.h> 
#include <ctype.h>  // Para isdigit
#include <sys/wait.h>

#define LINELEN 4096 // Longitud máxima para buffers
#define CMD_LEN 256  // Longitud máxima para comandos del usuario
#define MODE_PASV 0
#define MODE_PORT 1
extern int errno;

int connectTCP(const char *host, const char *service);
int errexit(const char *format, ...);

// Prototipos de funciones del cliente
int sendCmd(int s, const char *cmd, char *buf);
int processPasvResponse(int s, char *buf);
int negotiatePORT(int s_control, char *buf);
void handlePut(int s, const char *filename, char *buf, int mode);
void handleGet(int s, const char *filename, char *buf, int mode);

void handleDir(int s, const char *list_cmd, char *buf, const char *host);
// Prototipos de extra crédito
int handleMkd(int s, const char *dirname, char *buf);
int handlePwd(int s, char *buf);
int handleDelete(int s, const char *filename, char *buf);
void clientLoop(int s, const char *host);
// -------------------------------------------------------------------
// # FUNCIÓN sendCmd: Envía comando y verifica el código de respuesta
// Devuelve el código de respuesta (ej: 220, 230, 550)
// -------------------------------------------------------------------
int sendCmd(int s, const char *cmd, char *buf) {
    int n, bytes_escritos;
    char full_cmd[LINELEN];
    int response_code = 0;

    // 1. Preparar comando
    n = strlen(cmd);
    if (n >= LINELEN - 3) {
        fprintf(stderr, "Comando demasiado largo: %s\n", cmd);
        return 0;
    }
    strcpy(full_cmd, cmd);
    strcat(full_cmd, "\r\n");

    // 2. Escribir
    bytes_escritos = write(s, full_cmd, strlen(full_cmd));
    if (bytes_escritos < 0) errexit("Error en write: %s\n", strerror(errno));

    // 3. Bucle de Lectura 
    while (1) {
        memset(buf, 0, LINELEN);
        n = read(s, buf, LINELEN - 1);
        
        if (n < 0) errexit("Error en read: %s\n", strerror(errno));
        if (n == 0) {
            fprintf(stderr, "SVR: Conexión cerrada.\n");
            return 0;
        }
        
        buf[n] = '\0';
        
        response_code = 0;
        if (isdigit(buf[0]) && isdigit(buf[1]) && isdigit(buf[2])) {
            response_code = atoi(buf);
        }

        if (response_code == 226 || response_code == 426) {
            printf("SVR [Ignorado/Async]: %s", buf);
            continue; 
        }

        printf("SVR: [CODE:%d] %s", response_code, buf);
        break;
    }
    
    return response_code;
}
// -------------------------------------------------------------------
// # FUNCIÓN processPasvResponse: Envía PASV, parsea la respuesta y conecta
// Devuelve el socket de datos conectado (sdata) o -1 si falla.
// -------------------------------------------------------------------
int processPasvResponse(int s, char *buf) {
    int sdata = -1;
    char pasv_cmd[] = "PASV";
    int h1, h2, h3, h4, p1, p2;
    int port;
    char ip_addr[32];
    char port_str[8];
    char *p, *start_of_numbers;
    int rc;

    // 1. Enviar el comando PASV
    printf("CLI: Enviando comando PASV...\n");
    if (sendCmd(s, pasv_cmd, buf) != 227) { // 227 Entering Passive Mode (h1,h2,h3,h4,p1,p2)
        fprintf(stderr, "Error: Servidor no respondió con 227 PASV.\n");
        return -1;
    }
    
    // 2. Buscar el inicio de los datos de IP y Puerto: '('
    p = strchr(buf, '(');
    if (p == NULL) {
        fprintf(stderr, "Respuesta PASV inválida: No se encontró '('.\n");
        return -1;
    }
    start_of_numbers = p + 1;

    // 3. Parsear los 6 números
    rc = sscanf(start_of_numbers, "%d,%d,%d,%d,%d,%d", 
                &h1, &h2, &h3, &h4, &p1, &p2);
    
    if (rc != 6) {
        fprintf(stderr, "Error: Fallo al parsear 6 campos de la respuesta PASV (leídos: %d).\n", rc);
        return -1;
    }

    // 4. Calcular el número de puerto y construir la IP
    port = p1 * 256 + p2;
    sprintf(ip_addr, "%d.%d.%d.%d", h1, h2, h3, h4);
    sprintf(port_str, "%d", port);

    printf("CLI: Entering Passive Mode (%s:%s)\n", ip_addr, port_str);
    usleep(500000);
    // 5. Conectar al socket de datos
    printf("CLI: Conectando socket de datos (PASV) a %s:%s...\n", ip_addr, port_str);
    sdata = connectTCP(ip_addr, port_str);

    if (sdata < 0) {
        fprintf(stderr, "Error: Fallo al conectar socket de datos PASV.\n");
        return -1;
    }

    return sdata;
}
/*------------------------------------------------------------------------
 * negotiatePORT - Crea listener, envía PORT y retorna socket de escucha
 *------------------------------------------------------------------------
 */
int negotiatePORT(int s_control, char *buf) {
    int s_listen;
    struct sockaddr_in local_addr, control_addr;
    socklen_t len;
    int mi_puerto, p1, p2;
    char *mi_ip_str;
    char ip_formateada[64];
    char cmd_port[CMD_LEN];
    int rc;

    s_listen = socket(PF_INET, SOCK_STREAM, 0);
    if (s_listen < 0) {
        fprintf(stderr, "Error socket(): %s\n", strerror(errno));
        return -1;
    }

    /* Bind a puerto 0 (aleatorio) */
    memset(&local_addr, 0, sizeof(local_addr));
    local_addr.sin_family = AF_INET;
    local_addr.sin_addr.s_addr = INADDR_ANY;
    local_addr.sin_port = htons(0); // 0 = OS elige libre

    if (bind(s_listen, (struct sockaddr *)&local_addr, sizeof(local_addr)) < 0) {
        fprintf(stderr, "Error bind(): %s\n", strerror(errno));
        close(s_listen);
        return -1;
    }

    if (listen(s_listen, 1) < 0) {
        fprintf(stderr, "Error listen(): %s\n", strerror(errno));
        close(s_listen);
        return -1;
    }

    /* Obtener Puerto asignado localmente */
    len = sizeof(local_addr);
    if (getsockname(s_listen, (struct sockaddr *)&local_addr, &len) < 0) {
        fprintf(stderr, "Error getsockname (listen): %s\n", strerror(errno));
        close(s_listen);
        return -1;
    }
    mi_puerto = ntohs(local_addr.sin_port);

    /* Obtener IP (basado en el socket de control conectado) */
    len = sizeof(control_addr);
    if (getsockname(s_control, (struct sockaddr *)&control_addr, &len) < 0) {
        fprintf(stderr, "Error getsockname (control): %s\n", strerror(errno));
        close(s_listen);
        return -1;
    }
    mi_ip_str = inet_ntoa(control_addr.sin_addr);

    /* Formatear para comando PORT  */
    strcpy(ip_formateada, mi_ip_str);
    for (char *p = ip_formateada; *p; p++) {
        if (*p == '.') *p = ',';
    }

    p1 = mi_puerto / 256;
    p2 = mi_puerto % 256;

    sprintf(cmd_port, "PORT %s,%d,%d", ip_formateada, p1, p2);
    printf("CLI: (Modo Activo) Enviando: %s\n", cmd_port);

    /* Enviar comando al Servidor */
    rc = sendCmd(s_control, cmd_port, buf);
    if (rc != 200) {
        fprintf(stderr, "Error: Servidor rechazó PORT (Cod %d).\n", rc);
        close(s_listen);
        return -1;
    }

    /* Retornar socket */
    return s_listen;
}

/*------------------------------------------------------------------------
 * handleGet - Descarga archivo usando PASV o PORT según 'mode'
 *------------------------------------------------------------------------
 */
void handleGet(int s, const char *filename, char *buf, int mode) {
    int sdata = -1, s_listen = -1;
    int rc;
    FILE *fp;
    pid_t pid;
    char cmd[CMD_LEN];

    fp = fopen(filename, "wb");
    if (fp == NULL) {
        fprintf(stderr, "Error: No se puede crear el archivo local '%s': %s\n", 
                filename, strerror(errno));
        return;
    }

    printf("PADRE: Negociando descarga de %s (Modo: %s)...\n", 
           filename, (mode == MODE_PASV ? "PASV" : "ACTIVO"));

    //  (Serializado)
    
    if (mode == MODE_PASV) {
        sdata = processPasvResponse(s, buf); // El padre conecta (TCP connect)
    } else {
        s_listen = negotiatePORT(s, buf);    // El padre escucha (TCP listen)
    }

    if (mode == MODE_PASV && sdata < 0) { fclose(fp); unlink(filename); return; }
    if (mode == MODE_PORT && s_listen < 0) { fclose(fp); unlink(filename); return; }

    // Enviar comando RETR 
    sprintf(cmd, "RETR %s", filename);
    rc = sendCmd(s, cmd, buf);

    // Esperamos 150 (File status okay; about to open data connection)
    if (rc != 150) { 
        fprintf(stderr, "Error: Servidor rechazó la descarga.\n");
        if (mode == MODE_PASV) close(sdata);
        if (mode == MODE_PORT) close(s_listen);
        fclose(fp);
        unlink(filename); // Borramos el archivo vacío que creamos
        return;
    }

    // (Solo PORT): aceptar conexión
    if (mode == MODE_PORT) {
        printf("PADRE: Esperando conexión del servidor (accept)...\n");
        sdata = accept(s_listen, NULL, NULL);
        close(s_listen); 
        
        if (sdata < 0) {
            perror("Error en accept");
            fclose(fp);
            unlink(filename);
            return;
        }
    }

    
    pid = fork();
    
    if (pid < 0) {
        errexit("Error fork: %s\n", strerror(errno));
    }

    if (pid == 0) { 
        // ============ PROCESO HIJO ============
        char data_buf[LINELEN];
        int n;
        
        printf("HIJO (%d): Recibiendo %s...\n", getpid(), filename);
        
        while ((n = read(sdata, data_buf, LINELEN)) > 0) {
            fwrite(data_buf, 1, n, fp);
            // usleep(1000); // Descomentar para ver concurrencia en archivos pequeños
        }

        if (n < 0) {
            fprintf(stderr, "HIJO (%d): Error de red al recibir.\n", getpid());
        } else {
            printf("HIJO (%d): Descarga finalizada.\n", getpid());
        }
        
        fclose(fp);
        close(sdata);
        exit(0); // Fin del hijo
    }

    // ============ PROCESO PADRE ============
    printf("PADRE: Descarga delegada al hijo %d.\n", pid);
    fclose(fp);    
    close(sdata);  
    
}

/*------------------------------------------------------------------------
 * handlePut - Sube archivo usando PASV o PORT según el parámetro 'mode'
 *------------------------------------------------------------------------
 */

void handlePut(int s, const char *filename, char *buf, int mode) {
    int sdata = -1, s_listen = -1;
    int rc;
    FILE *fp;
    pid_t pid;
    char cmd[CMD_LEN];

    fp = fopen(filename, "rb");
    if (fp == NULL) {
        fprintf(stderr, "Error: No se encuentra el archivo local '%s'\n", filename);
        return;
    }

    printf("PADRE: Negociando subida de %s (Modo: %s)...\n", 
           filename, (mode == MODE_PASV ? "PASV" : "ACTIVO"));

    
    if (mode == MODE_PASV) {
        sdata = processPasvResponse(s, buf); // El padre conecta
    } else {
        s_listen = negotiatePORT(s, buf);   // El padre escucha
    }

    if (mode == MODE_PASV && sdata < 0) { fclose(fp); return; }
    if (mode == MODE_PORT && s_listen < 0) { fclose(fp); return; }

    // Enviar comando STOR 
    sprintf(cmd, "STOR %s", filename);
    rc = sendCmd(s, cmd, buf);

    // Esperamos 150 (Opening data connection)
    if (rc != 150) { 
        fprintf(stderr, "Error: Servidor rechazó la transferencia.\n");
        if (mode == MODE_PASV) close(sdata);
        if (mode == MODE_PORT) close(s_listen);
        fclose(fp);
        return;
    }

    // (Solo PORT): aceptar conexión
    if (mode == MODE_PORT) {
        printf("PADRE: Esperando conexión del servidor (accept)...\n");
        sdata = accept(s_listen, NULL, NULL);
        close(s_listen); 
        if (sdata < 0) {
            perror("Error en accept");
            fclose(fp);
            return;
        }
    }

    
    pid = fork();
    
    if (pid < 0) {
        errexit("Error fork: %s\n", strerror(errno));
    }

    if (pid == 0) { 
        // ============ PROCESO HIJO ============
        char data_buf[LINELEN];
        int n;
        
        printf("HIJO (%d): Transfiriendo %s...\n", getpid(), filename);
        
        while ((n = fread(data_buf, 1, LINELEN, fp)) > 0) {
            if (write(sdata, data_buf, n) < 0) break;
            // usleep(1000); // Descomentar para ver la concurrencia más clara
        }

        printf("HIJO (%d): Fin de transferencia.\n", getpid());
        
        fclose(fp);
        close(sdata);
        exit(0); 
    }

    // ============ PROCESO PADRE ============
    printf("PADRE: Transferencia delegada al hijo %d.\n", pid);
    fclose(fp);    
    close(sdata);  
    
}
// -------------------------------------------------------------------
// # FUNCIÓN handleDir: Gestiona el listado de directorio (LIST/NLST)
// -------------------------------------------------------------------
void handleDir(int s, const char *list_cmd, char *buf, const char *host) {
    pid_t pid;
    
    // 1. Clonar el proceso:
    pid = fork();
    
    if (pid < 0) {
        errexit("Error al hacer fork para dir/list: %s\n", strerror(errno));
    }

    if (pid == 0) { // --- PROCESO HIJO (El que recibe el listado) ---
        int sdata, rc, n;
        char data_buf[LINELEN];
        
        printf("HIJO (%d): Obteniendo listado de directorio (%s).\n", getpid(), list_cmd);
        
        // 1a. Entrar en modo PASIVO 
        sdata = processPasvResponse(s, buf);
        if (sdata < 0) {
            fprintf(stderr, "HIJO (%d): ERROR CRÍTICO: No se pudo establecer conexión de datos. Terminando.\n", getpid());
            exit(1);
        }

        // 1b. Enviar el comando LIST o NLST
        rc = sendCmd(s, list_cmd, buf);

        if (rc != 150) { // 150 File status okay; about to open data connection
            fprintf(stderr, "HIJO (%d): Servidor no respondió con 150 para %s.\n", getpid(), list_cmd);
            close(sdata);
            exit(1); 
        }

        printf("HIJO (%d): Recibiendo listado...\n", getpid());
        printf("----------------- INICIO Listado -----------------\n");
        
        while ((n = read(sdata, data_buf, LINELEN)) > 0) {
            write(STDOUT_FILENO, data_buf, n);
        }
        
        if (n < 0) {
            fprintf(stderr, "HIJO (%d): Error durante la lectura de datos: %s\n", getpid(), strerror(errno));
        }
        
        printf("\n------------------ FIN Listado ------------------\n");
        
        close(sdata);

        n = read(s, buf, LINELEN - 1);
        if (n > 0) {
            buf[n] = '\0';
            printf("SVR: %s", buf); // Muestra el "226 Transfer complete"
        }
        
        exit(0); 
    }
    
    // --- PROCESO PADRE ---
    printf("PADRE: Listado de directorio iniciado por el proceso hijo %d.\n", pid);
}
// -------------------------------------------------------------------
// # EXTRA CRÉDITO: Comandos simples (MKD, PWD, DELE)
// -------------------------------------------------------------------
int handleMkd(int s, const char *dirname, char *buf) {
    char cmd[CMD_LEN];
    sprintf(cmd, "MKD %s", dirname);
    return sendCmd(s, cmd, buf); // Espera 257 o 550
}

int handlePwd(int s, char *buf) {
    char cmd[] = "PWD";
    return sendCmd(s, cmd, buf); // Espera 257
}

int handleDelete(int s, const char *filename, char *buf) {
    char cmd[CMD_LEN];
    sprintf(cmd, "DELE %s", filename);
    return sendCmd(s, cmd, buf); // Espera 250 o 550
}

// -------------------------------------------------------------------
// # FUNCIÓN clientLoop: Bucle principal de interacción (CONCURRENTE)
// -------------------------------------------------------------------

void clientLoop(int s, const char *host) {
    char user_input[CMD_LEN];
    char buf[LINELEN];
    char *token;
    char cmd_str[CMD_LEN];
    
    printf("\n--- Cliente FTP Interactivo (Concurrente & Híbrido) ---\n");
    printf("Comandos disponibles: help, dir, get, put, pget, pput, cd, pwd, mkd, dele, quit\n");
    
    while (1) {
        // 1. Limpieza de Zombies (Non-blocking)
        while (waitpid(-1, NULL, WNOHANG) > 0);

        printf("ftp@%s> ", host);
        
        // 2. Leer entrada
        if (fgets(user_input, CMD_LEN, stdin) == NULL) break;
        
        // Limpiar saltos de línea
        user_input[strcspn(user_input, "\r\n")] = 0;
        if (strlen(user_input) == 0) continue;

        // Tokenizar
        strcpy(cmd_str, user_input);
        token = strtok(cmd_str, " ");
        if (token == NULL) continue;

        // Comandos de Control 

        if (strcmp(token, "quit") == 0) {
            printf("CLI: Cerrando sesión...\n");
            sendCmd(s, "QUIT", buf); 
            while (wait(NULL) > 0); // Esperar a todos los hijos
            break;

        } else if (strcmp(token, "help") == 0) {
            printf("\n--------------------------------------------------------------------------------\n");
            printf("| COMANDOS FTP (Cliente Híbrido & Concurrente)                                  |\n");
            printf("--------------------------------------------------------------------------------\n");
            printf("| COMANDO       | PROTOCOLO   | DESCRIPCIÓN                                     |\n");
            printf("--------------------------------------------------------------------------------\n");
            printf("| help          | N/A         | Muestra esta lista de ayuda.                    |\n");
            printf("| dir [args]    | LIST/NLST   | Listar archivos (Soporta argumentos como -l).   |\n");
            printf("| cd <dir>      | CWD         | Cambiar directorio de trabajo remoto.           |\n");
            printf("| pwd           | PWD         | Mostrar el directorio actual remoto.            |\n");
            printf("| mkd <dir>     | MKD         | Crear un nuevo directorio en el servidor.       |\n");
            printf("| dele <file>   | DELE        | Eliminar un archivo en el servidor.             |\n");
            printf("| quit          | QUIT        | Cerrar sesión y salir del cliente.              |\n");
            printf("--------------------------------------------------------------------------------\n");
            printf("| TRANSFERENCIAS (Soporta múltiples archivos a la vez)                          |\n");
            printf("--------------------------------------------------------------------------------\n");
            printf("| get <files>   | RETR + PASV | Descargar (Modo PASIVO - Recomendado).          |\n");
            printf("| put <files>   | STOR + PASV | Subir (Modo PASIVO - Recomendado).              |\n");
            printf("| pget <files>  | RETR + PORT | Descargar (Modo ACTIVO/PORT).                   |\n");
            printf("| pput <files>  | STOR + PORT | Subir (Modo ACTIVO/PORT).                       |\n");
            printf("--------------------------------------------------------------------------------\n");

        } else if (strcmp(token, "pwd") == 0) {
            handlePwd(s, buf);

        } else if (strcmp(token, "cd") == 0) {
            char *dir = strtok(NULL, " ");
            char ftp_cmd[CMD_LEN];
            if (dir) {
                sprintf(ftp_cmd, "CWD %s", dir);
                sendCmd(s, ftp_cmd, buf);
            } else printf("Uso: cd <directorio>\n");

        } else if (strcmp(token, "mkd") == 0) {
            char *dir = strtok(NULL, " ");
            if (dir) handleMkd(s, dir, buf); else printf("Uso: mkd <directorio>\n");

        } else if (strcmp(token, "dele") == 0) {
            char *file = strtok(NULL, " ");
            if (file) handleDelete(s, file, buf); else printf("Uso: dele <archivo>\n");

        } else if (strcmp(token, "dir") == 0) {
            char list_cmd[CMD_LEN] = "NLST";
            char temp_input[CMD_LEN];
            strcpy(temp_input, user_input);
            strtok(temp_input, " "); 
            char *args = strtok(NULL, ""); 
            if (args != NULL) sprintf(list_cmd, "LIST %s", args);
            
            handleDir(s, list_cmd, buf, host); 

        // Comandos de Transferencia (Híbridos)
        
        // Maneja: get (pasv), put (pasv), pget (port), pput (port)
        } else if (strcmp(token, "get") == 0 || strcmp(token, "put") == 0 ||
                   strcmp(token, "pget") == 0 || strcmp(token, "pput") == 0) {
            
            char *arg;
            int mode = MODE_PASV; // Por defecto Pasivo
            int is_get = 1;       // Por defecto Get

            // 1. Determinar Modo y Dirección basado en el comando
            if (token[0] == 'p' && token[1] == 'p') { // pput
                mode = MODE_PORT;
                is_get = 0; 
            } else if (token[0] == 'p' && token[1] == 'g') { // pget
                mode = MODE_PORT;
                is_get = 1;
            } else if (token[0] == 'p') { // put
                mode = MODE_PASV;
                is_get = 0;
            } else { // get
                mode = MODE_PASV;
                is_get = 1;
            }

            int files_initiated = 0;
            while ((arg = strtok(NULL, " ")) != NULL) {
                if (is_get) {
                    handleGet(s, arg, buf, mode);
                } else {
                    handlePut(s, arg, buf, mode);
                }
                files_initiated++;
            }

            if (files_initiated == 0) {
                printf("Uso: %s <archivo1> [archivo2] ...\n", token);
            }

        } else {
            printf("Comando desconocido.\n");
        }
    }
}
// -------------------------------------------------------------------
// # FUNCIÓN main: Inicialización y Autenticación
// -------------------------------------------------------------------
int main(int argc, char *argv[]) {
    char *host, *port_service, *username, *password;
    char cmd[LINELEN], buf[LINELEN];
    int s; // Socket de control
    int rc;

    if (argc != 5) {
        fprintf(stderr, "Uso: %s <host> <puerto/servicio> <usuario> <password>\n", argv[0]);
        exit(1);
    }

    host = argv[1];
    port_service = argv[2];
    username = argv[3];
    password = argv[4];

    // Conectar al servidor FTP (conexión de control)
    printf("CLI: Conectando a %s en servicio %s...\n", host, port_service);
    s = connectTCP(host, port_service);

    read(s, buf, LINELEN - 1);
    buf[LINELEN - 1] = '\0';
    printf("SVR: %s", buf); // Imprime el saludo 220

    if (atoi(buf) != 220) {
        errexit("Saludo inicial no es 220. Abortando.\n");
    }

    // Autenticación: USER
    printf("CLI: Autenticando usuario...\n");
    sprintf(cmd, "USER %s", username);
    rc = sendCmd(s, cmd, buf);
    if (rc != 331) { // 331 User name okay, need password
        errexit("Fallo en USER (Cod %d).\n", rc);
    }

    // Autenticación: PASS
    printf("CLI: Enviando contraseña...\n");
    sprintf(cmd, "PASS %s", password);
    rc = sendCmd(s, cmd, buf);
    if (rc != 230) { // 230 User logged in, proceed.
        errexit("Fallo en PASS (Cod %d).\n", rc);
    }
    printf("CLI: Autenticación exitosa.\n");

    sprintf(cmd, "TYPE I"); // I = Image (Binary)
    sendCmd(s, cmd, buf); // Espera 200

    clientLoop(s, host);

    close(s);
    return 0;
}
