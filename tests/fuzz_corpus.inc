// fuzz_corpus.inc — repassa o corpus mínimo versionado de um fuzzer (os arquivos de
// tests/fuzz/<módulo>/) pelo alvo dele, nos testes do módulo: cada entrada que o fuzzer guardou
// (as sementes e as que acharam caminhos novos ou já derrubaram o leitor) vira teste de regressão,
// rodado sob ASan e UBSan em todo ./build.sh test. Os testes rodam da raiz do repositório.

#include <dirent.h>
#include <stdio.h>

typedef void Fuzz_CorpusFn(void *user, const u8 *data, u64 size);

// Chama `run` com cada arquivo de `dir`; devolve quantos foram (0 se a pasta não abre).
static u32 fuzz_corpus_replay(Arena *arena, const char *dir, Fuzz_CorpusFn *run, void *user)
{
    DIR *folder = opendir(dir);
    if (folder == nullptr) {
        fprintf(stderr, "corpus %s: a pasta não abre\n", dir);
        return 0;
    }
    u32 count = 0;
    for (struct dirent *entry = readdir(folder); entry != nullptr; entry = readdir(folder)) {
        if (entry->d_name[0] == '.') {
            continue; // ".", ".." e os ocultos
        }
        TempArena temp = temp_begin(arena);
        Str8 path = str8_fmt(temp.arena, "%s/%s", dir, entry->d_name);
        FILE *file = fopen((const char *) path.data, "rb");
        ASSERT(file != nullptr);
        u8 *data = PUSH_ARRAY_NO_ZERO(temp.arena, u8, MB(1));
        u64 size = fread(data, 1, MB(1), file);
        ASSERT(ferror(file) == 0 && feof(file) != 0 && "entrada do corpus maior que 1 MiB");
        fclose(file);
        run(user, data, size);
        count++;
        temp_end(temp);
    }
    closedir(folder);
    return count;
}
