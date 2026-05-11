#pragma once

#define MAX_FILES    8
#define MAX_NAMELEN  32
#define MAX_FILESIZE 512

typedef struct {
    char         name[MAX_NAMELEN];
    char         data[MAX_FILESIZE];
    unsigned int size;
    int          used;
} ramdisk_entry_t;

void             vfs_init(void);
int              vfs_create(const char *name);              /* retorna fd ou -1 */
int              vfs_open(const char *name);                /* retorna fd ou -1 */
int              vfs_write(int fd, const char *data);       /* retorna bytes ou -1 */
int              vfs_read(int fd, char *buf, unsigned int maxlen); /* retorna bytes ou -1 */
ramdisk_entry_t *vfs_get(int fd);                           /* ponteiro para entrada ou NULL */
