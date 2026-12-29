#include "darkland/shell.h"

int main(void) {
    static dl_shell_t shell;
    if (dl_shell_init(&shell, NULL) != 0) return 1;
    const int status = dl_repl(&shell);
    dl_shell_destroy(&shell);
    return status;
}
