// vfs_falha.h — um VFS do SQLite para os testes de falha de disco: repassa tudo ao VFS padrão e,
// armado (vfs_falha_armar), recusa as escritas depois de um orçamento de bytes, como um disco que
// enche no meio de uma gravação (SQLITE_FULL), ou como um erro de E/S (SQLITE_IOERR_WRITE). Vira o
// VFS padrão do processo enquanto instalado (vfs_falha_instalar / vfs_falha_remover): os bancos
// abertos nesse meio usam ele. Só para testes de uma thread.
#ifndef TEST_VFS_FALHA_H
#define TEST_VFS_FALHA_H

typedef struct VfsFalha {
    sqlite3_vfs vfs;
    sqlite3_vfs *real;
    bool armed;
    i64 budget;   // bytes que ainda podem ser escritos (armado)
    int code;     // o que a escrita recusada devolve
    u32 refusals; // escritas recusadas desde o armar
} VfsFalha;

static VfsFalha vfs_falha;

typedef struct VfsFalhaFile {
    sqlite3_file base;
    sqlite3_file *real; // logo depois desta struct (szOsFile do real)
} VfsFalhaFile;

static int vfs_falha_close(sqlite3_file *f)
{
    sqlite3_file *real = ((VfsFalhaFile *) f)->real;
    return real->pMethods != nullptr ? real->pMethods->xClose(real) : SQLITE_OK;
}

static int vfs_falha_read(sqlite3_file *f, void *buf, int amount, sqlite3_int64 offset)
{
    sqlite3_file *real = ((VfsFalhaFile *) f)->real;
    return real->pMethods->xRead(real, buf, amount, offset);
}

static int vfs_falha_write(sqlite3_file *f, const void *buf, int amount, sqlite3_int64 offset)
{
    if (vfs_falha.armed) {
        if (vfs_falha.budget < amount) {
            vfs_falha.refusals++;
            return vfs_falha.code;
        }
        vfs_falha.budget -= amount;
    }
    sqlite3_file *real = ((VfsFalhaFile *) f)->real;
    return real->pMethods->xWrite(real, buf, amount, offset);
}

#define VFS_FALHA_PASS(name, sig, call)                  \
    static int vfs_falha_##name sig                      \
    {                                                    \
        sqlite3_file *real = ((VfsFalhaFile *) f)->real; \
        return real->pMethods->call;                     \
    }
VFS_FALHA_PASS(truncate, (sqlite3_file * f, sqlite3_int64 size), xTruncate(real, size))
VFS_FALHA_PASS(sync, (sqlite3_file * f, int flags), xSync(real, flags))
VFS_FALHA_PASS(size, (sqlite3_file * f, sqlite3_int64 *size), xFileSize(real, size))
VFS_FALHA_PASS(lock, (sqlite3_file * f, int level), xLock(real, level))
VFS_FALHA_PASS(unlock, (sqlite3_file * f, int level), xUnlock(real, level))
VFS_FALHA_PASS(check, (sqlite3_file * f, int *out), xCheckReservedLock(real, out))
VFS_FALHA_PASS(control, (sqlite3_file * f, int op, void *arg), xFileControl(real, op, arg))
VFS_FALHA_PASS(sector, (sqlite3_file * f), xSectorSize(real))
VFS_FALHA_PASS(caps, (sqlite3_file * f), xDeviceCharacteristics(real))
VFS_FALHA_PASS(shm_map, (sqlite3_file * f, int page, int size, int extend, void volatile **out),
               xShmMap(real, page, size, extend, out))
VFS_FALHA_PASS(shm_lock, (sqlite3_file * f, int offset, int n, int flags),
               xShmLock(real, offset, n, flags))
VFS_FALHA_PASS(shm_unmap, (sqlite3_file * f, int remove), xShmUnmap(real, remove))
VFS_FALHA_PASS(fetch, (sqlite3_file * f, sqlite3_int64 offset, int amount, void **out),
               xFetch(real, offset, amount, out))
VFS_FALHA_PASS(unfetch, (sqlite3_file * f, sqlite3_int64 offset, void *page),
               xUnfetch(real, offset, page))
#undef VFS_FALHA_PASS

static void vfs_falha_barrier(sqlite3_file *f)
{
    sqlite3_file *real = ((VfsFalhaFile *) f)->real;
    real->pMethods->xShmBarrier(real);
}

static const sqlite3_io_methods VFS_FALHA_METHODS = {
    .iVersion = 3,
    .xClose = vfs_falha_close,
    .xRead = vfs_falha_read,
    .xWrite = vfs_falha_write,
    .xTruncate = vfs_falha_truncate,
    .xSync = vfs_falha_sync,
    .xFileSize = vfs_falha_size,
    .xLock = vfs_falha_lock,
    .xUnlock = vfs_falha_unlock,
    .xCheckReservedLock = vfs_falha_check,
    .xFileControl = vfs_falha_control,
    .xSectorSize = vfs_falha_sector,
    .xDeviceCharacteristics = vfs_falha_caps,
    .xShmMap = vfs_falha_shm_map,
    .xShmLock = vfs_falha_shm_lock,
    .xShmBarrier = vfs_falha_barrier,
    .xShmUnmap = vfs_falha_shm_unmap,
    .xFetch = vfs_falha_fetch,
    .xUnfetch = vfs_falha_unfetch,
};

static int vfs_falha_open(sqlite3_vfs *vfs, sqlite3_filename name, sqlite3_file *file, int flags,
                          int *out_flags)
{
    (void) vfs;
    VfsFalhaFile *f = (VfsFalhaFile *) file;
    f->real = (sqlite3_file *) (f + 1);
    f->real->pMethods = nullptr;
    int rc = vfs_falha.real->xOpen(vfs_falha.real, name, f->real, flags, out_flags);
    // Sem os métodos do real (a abertura falhou), o SQLite não chama o xClose deste.
    f->base.pMethods = f->real->pMethods != nullptr ? &VFS_FALHA_METHODS : nullptr;
    return rc;
}

#define VFS_FALHA_REAL(name, sig, call) \
    static int vfs_falha_##name sig     \
    {                                   \
        (void) vfs;                     \
        return vfs_falha.real->call;    \
    }
VFS_FALHA_REAL(delete, (sqlite3_vfs * vfs, const char *name, int sync),
               xDelete(vfs_falha.real, name, sync))
VFS_FALHA_REAL(access, (sqlite3_vfs * vfs, const char *name, int flags, int *out),
               xAccess(vfs_falha.real, name, flags, out))
VFS_FALHA_REAL(full, (sqlite3_vfs * vfs, const char *name, int size, char *out),
               xFullPathname(vfs_falha.real, name, size, out))
VFS_FALHA_REAL(random, (sqlite3_vfs * vfs, int size, char *out),
               xRandomness(vfs_falha.real, size, out))
VFS_FALHA_REAL(sleep, (sqlite3_vfs * vfs, int us), xSleep(vfs_falha.real, us))
VFS_FALHA_REAL(time, (sqlite3_vfs * vfs, double *out), xCurrentTime(vfs_falha.real, out))
VFS_FALHA_REAL(error, (sqlite3_vfs * vfs, int size, char *out),
               xGetLastError(vfs_falha.real, size, out))
VFS_FALHA_REAL(time64, (sqlite3_vfs * vfs, sqlite3_int64 *out),
               xCurrentTimeInt64(vfs_falha.real, out))
#undef VFS_FALHA_REAL

// Instala o VFS como o padrão do processo (os bancos abertos depois usam ele).
static void vfs_falha_instalar(void)
{
    vfs_falha = (VfsFalha) {.real = sqlite3_vfs_find(nullptr)};
    ASSERT(vfs_falha.real != nullptr);
    vfs_falha.vfs = (sqlite3_vfs) {
        .iVersion = 2,
        .szOsFile = (int) sizeof(VfsFalhaFile) + vfs_falha.real->szOsFile,
        .mxPathname = vfs_falha.real->mxPathname,
        .zName = "falha",
        .xOpen = vfs_falha_open,
        .xDelete = vfs_falha_delete,
        .xAccess = vfs_falha_access,
        .xFullPathname = vfs_falha_full,
        .xRandomness = vfs_falha_random,
        .xSleep = vfs_falha_sleep,
        .xCurrentTime = vfs_falha_time,
        .xGetLastError = vfs_falha_error,
        .xCurrentTimeInt64 = vfs_falha_time64,
    };
    ASSERT(sqlite3_vfs_register(&vfs_falha.vfs, 1) == SQLITE_OK);
}

// Volta o VFS padrão de antes (feche antes os bancos abertos neste).
static void vfs_falha_remover(void)
{
    ASSERT(sqlite3_vfs_unregister(&vfs_falha.vfs) == SQLITE_OK);
    ASSERT(sqlite3_vfs_register(vfs_falha.real, 1) == SQLITE_OK);
}

// Daqui em diante, as escritas passam até `budget` bytes; a que passar devolve `code`.
static void vfs_falha_armar(i64 budget, int code)
{
    vfs_falha.armed = true;
    vfs_falha.budget = budget;
    vfs_falha.code = code;
    vfs_falha.refusals = 0;
}

static void vfs_falha_desarmar(void) { vfs_falha.armed = false; }

#endif // TEST_VFS_FALHA_H
