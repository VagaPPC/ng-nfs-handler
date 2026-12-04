/* bin2h: come "xxd -i", per la compilazione nativa sull'Amiga (dove xxd
 * di solito non c'e').
 *
 *   bin2h FILE NOME > FILE.h
 *
 * scrive "unsigned char NOME[] = { ... }; unsigned int NOME_len = N;",
 * gli stessi nomi di xxd -i (NFSPrefs: mountlist.info -> mountlist_info).
 */
#include <stdio.h>

int main(int argc, char **argv)
{
    FILE *f;
    int c;
    unsigned long n = 0;

    if (argc != 3) {
        fprintf(stderr, "uso: bin2h FILE NOME\n");
        return 20;
    }
    f = fopen(argv[1], "rb");
    if (!f) {
        fprintf(stderr, "bin2h: impossibile aprire %s\n", argv[1]);
        return 20;
    }
    printf("unsigned char %s[] = {", argv[2]);
    while ((c = fgetc(f)) != EOF) {
        printf("%s%s0x%02x", n ? "," : "", n % 12 ? " " : "\n  ", c);
        n++;
    }
    printf("\n};\nunsigned int %s_len = %lu;\n", argv[2], n);
    fclose(f);
    return 0;
}
