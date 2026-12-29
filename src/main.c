#include "darkland/shell.h"

int main(void) {
    static dl_shell_t shell;
    if (dl_shell_init(&shell, NULL) != 0) return 1;
    const int status = dl_repl(&shell);
    (void)dl_shell_wait_jobs(&shell, stdout);
    dl_shell_destroy(&shell);
    return status;
}
