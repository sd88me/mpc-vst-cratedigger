/* Offline test: the Discogs token file's path reaches the core's child processes (the search daemon). Prints OK or FAIL. */
#include "../src/dsp/yt_stream_plugin.c"

int main(void) {
    int fds[2], status = 0;
    char out[256] = {0};
    setenv("CRATEDIG_TOKEN_FILE", "/stale", 1);
    yt_set_token_file("/a folder/sd88me - VST - Crate Digger/discogs_token.txt");
    if (pipe(fds) != 0) return 2;
    char *argv[] = { (char *)"sh", (char *)"-c", (char *)"printf %s \"$CRATEDIG_TOKEN_FILE\"", NULL };
    pid_t pid = yt_spawn("/bin/sh", argv, -1, fds[1], 0);
    close(fds[1]);
    ssize_t n = read(fds[0], out, sizeof(out) - 1);
    if (pid > 0) waitpid(pid, &status, 0);
    int ok = pid > 0 && n > 0 && strcmp(out, "/a folder/sd88me - VST - Crate Digger/discogs_token.txt") == 0;
    printf(ok ? "OK\n" : "FAIL: the child saw '%s'\n", out);
    return ok ? 0 : 1;
}
