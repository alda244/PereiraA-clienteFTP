# Cliente FTP Concurrente

Cliente FTP interactivo implementado en C que soporta transferencias concurrentes de múltiples archivos mediante procesos paralelos. Compatible con los modos de conexión PASV (pasivo) y PORT (activo).

## Características

- **Transferencias concurrentes**: Capacidad de transferir múltiples archivos simultáneamente manteniendo activa la conexión de control
- **Arquitectura híbrida**: Soporte para modos PASV y PORT
- **Protocolo completo**: Implementación de comandos básicos y extendidos del RFC 959
- **Interfaz interactiva**: Shell FTP con prompt de usuario

## Requisitos del Sistema

### Librerías del Sistema
- `sys/types.h` - Tipos de datos del sistema
- `sys/socket.h` - API de sockets
- `netinet/in.h` - Estructuras de direcciones de Internet
- `arpa/inet.h` - Conversión de direcciones IP
- `netdb.h` - Resolución de nombres de host
- `sys/wait.h` - Control de procesos hijo
- `unistd.h` - Operaciones POSIX (read, write, close, fork)
- `stdio.h`, `stdlib.h`, `string.h`, `errno.h`, `ctype.h` - Utilidades estándar de C

### Librerías Personalizadas Requeridas
El cliente utiliza las siguientes funciones auxiliares (deben estar compiladas y enlazadas):

- `connectTCP(host, service)` - Establece conexión TCP con el servidor
- `connectsock(host, service, transport)` – Crea y conecta un socket (TCP o UDP) al host especificado.
- `errexit(format, ...)` - Manejo de errores 

## Compilación

```bash
# Con Makefile (recomendado)
make

# Compilación manual
gcc -o PereiraA-clienteFTP PereiraA-clienteFTP.c connectTCP.c connectsock.c errexit.c 
```

## Ejecución

```bash
./clienteFTP <host> <puerto> <usuario> <contraseña>
```

### Ejemplo
```bash
./clienteFTP localhost 21 user 1234
```

## Comandos Implementados

### Comandos Básicos (RFC 959)

| Comando | Protocolo FTP | Descripción |
|---------|---------------|-------------|
| `help` | - | Muestra la lista de comandos disponibles |
| `dir [args]` | LIST/NLST | Lista archivos del directorio remoto |
| `cd <directorio>` | CWD | Cambia el directorio de trabajo remoto |
| `quit` | QUIT | Cierra la sesión y finaliza el cliente |

### Transferencia de Archivos (Modo PASV - Recomendado)

| Comando | Protocolo FTP | Descripción |
|---------|---------------|-------------|
| `get <archivo1> [archivo2] ...` | RETR + PASV | Descarga uno o más archivos en modo pasivo |
| `put <archivo1> [archivo2] ...` | STOR + PASV | Sube uno o más archivos en modo pasivo |

### Transferencia de Archivos (Modo PORT - Activo)

| Comando | Protocolo FTP | Descripción |
|---------|---------------|-------------|
| `pget <archivo1> [archivo2] ...` | RETR + PORT | Descarga archivos en modo activo |
| `pput <archivo1> [archivo2] ...` | STOR + PORT | Sube archivos en modo activo |

### Comandos Extendidos

| Comando | Protocolo FTP | Descripción |
|---------|---------------|-------------|
| `pwd` | PWD | Muestra el directorio de trabajo actual |
| `mkd <directorio>` | MKD | Crea un nuevo directorio en el servidor |
| `dele <archivo>` | DELE | Elimina un archivo del servidor remoto |

## Ejemplos de Uso

### Sesión Típica
```bash
# Iniciar cliente
./clienteFTP ftp.example.com 21 usuario contraseña

# Navegar directorios
ftp@localhost> pwd
ftp@localhost> dir -l
ftp@localhost> cd /public

# Descargar múltiples archivos (concurrente)
ftp@localhost> get archivo1.txt archivo2.pdf documento.zip

# Subir archivos
ftp@localhost> put reporte.pdf imagen.jpg

# Crear directorio y eliminar archivo
ftp@localhost> mkd backup
ftp@localhost> dele archivo_viejo.txt

# Salir
ftp@localhost> quit
```

### Transferencias Concurrentes
El cliente puede transferir múltiples archivos simultáneamente:

```bash
# Descargar 2 archivos en paralelo
ftp@localhost> get file1.zip file2.zip 

# El comando regresa inmediatamente mientras las transferencias continúan
# Los procesos hijo manejan cada transferencia de forma independiente
```

## Arquitectura de Concurrencia

El cliente implementa un modelo de concurrencia basado en procesos:

1. **Proceso Padre**: Mantiene la conexión de control y el shell interactivo
2. **Procesos Hijo**: Cada transferencia de archivo se ejecuta en un proceso independiente
3. **Sincronización**: El padre negocia la conexión de datos antes del `fork()` para evitar condiciones de carrera
4. **Limpieza**: Los procesos zombie se limpian automáticamente mediante `waitpid()` no bloqueante

## Notas Técnicas

- **Modo Binario**: El cliente establece automáticamente el modo `TYPE I` (binario) para garantizar integridad en la transferencia de archivos
- **Timeout**: No implementado, las operaciones esperan indefinidamente

## Limitaciones Conocidas

- No soporta transferencias en modo ASCII (solo binario)
- No implementa reinicio de transferencias (REST)
- El modo PORT puede no funcionar detrás de NAT/Firewall


## Autor

Alicia Pereira

