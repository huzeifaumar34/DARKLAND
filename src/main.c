#include "darkland/shell.h"

#include <string.h>

int dl_nanico(int argc, char **argv);

int main(int argc, char **argv) {
    /* The Android app links $PREFIX/bin/nanico to this executable, so bash can run the editor. */
    const char *slash = argc > 0 ? strrchr(argv[0], '/') : NULL;
    if (argc > 0 && strcmp(slash != NULL ? slash + 1 : argv[0], "nanico") == 0) return dl_nanico(argc, argv);

    static dl_shell_t shell;
    if (dl_shell_init(&shell, NULL) != 0) return 1;
    if (argc > 1 && strcmp(argv[1], "--bash") == 0) shell.startup = "bash";
    const int status = dl_repl(&shell);
    dl_shell_destroy(&shell);
    return status;
}
