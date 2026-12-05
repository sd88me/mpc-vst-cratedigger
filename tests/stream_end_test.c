/* Offline test: when the end of a direct stream is the end of the track, and when it broke off. Prints OK or FAIL. */
#include "../src/dsp/yt_stream_plugin.c"

static int failed;

static void expect(const char *what, int duration_sec, double from_sec, double arrived_sec, bool complete) {
    static yt_instance_t inst;
    inst.active_duration_sec = duration_sec;
    inst.base_abs = (uint64_t)(from_sec * MOVE_SAMPLE_RATE * 2);
    inst.write_abs = (uint64_t)(arrived_sec * MOVE_SAMPLE_RATE * 2);
    if (resolved_stream_complete(&inst) != complete) {
        printf("FAIL: %s\n", what);
        failed = 1;
    }
}

/* The real pipeline (shell, pipe, pump) with a stand-in ffmpeg that sends `sent_sec` seconds of silence and exits. It sends
 * nothing unless it was given the proxy and told to reconnect. */
static void play(const char *what, const char *dir, int sent_sec, int duration_sec, bool falls_back) {
    yt_instance_t *inst = calloc(1, sizeof(*inst));
    static int16_t out[8192];
    char path[600];
    FILE *f;
    int i;
    snprintf(path, sizeof(path), "%s/bin/ffmpeg", dir);
    f = fopen(path, "w");
    fprintf(f, "#!/bin/sh\ncase \"$*\" in *\"-reconnect 1 -reconnect_on_network_error 1 \"*\" -i \"*) ;; *) exit 1 ;; esac\n"
               "[ \"$http_proxy\" = http://127.0.0.1:4 ] && head -c %d /dev/zero\n", sent_sec * MOVE_SAMPLE_RATE * 4);
    fclose(f);
    chmod(path, 0755);
    pthread_mutex_init(&inst->resolve_mutex, NULL);
    snprintf(inst->module_dir, sizeof(inst->module_dir), "%s", dir);
    snprintf(inst->stream_provider, sizeof(inst->stream_provider), "youtube");
    snprintf(inst->stream_url, sizeof(inst->stream_url), "https://www.youtube.com/watch?v=x");
    snprintf(inst->resolved_proxy, sizeof(inst->resolved_proxy), "http://127.0.0.1:4");
    inst->resolved_duration_sec = duration_sec;
    if (start_stream_resolved(inst, "https://media.example/a") != 0) { printf("FAIL: %s: no pipeline\n", what); failed = 1; }
    for (i = 0; i < 200000 && !inst->input_done && !inst->resolved_fallback_attempted; i++) {
        pump_pipe(inst);
        if (ring_pop(inst, out, 8192) == 0) usleep(500);   /* play it, so a long track doesn't fill the buffer */
    }
    if (inst->resolved_fallback_attempted != falls_back || inst->input_done == falls_back) {
        printf("FAIL: %s (fallback %d, finished %d)\n", what, inst->resolved_fallback_attempted, inst->input_done);
        failed = 1;
    }
    stop_stream(inst);
    usleep(400000);                                          /* the reaper thread */
    free(inst);
}

int main(void) {
    char proxy[PROXY_MAX];
    char dir[] = "/tmp/cd-end-XXXXXX", bin[600];
    if (!mkdtemp(dir)) return 2;
    snprintf(bin, sizeof(bin), "%s/bin", dir);
    mkdir(bin, 0755);
    play("a whole track plays out", dir, 90, 90, false);
    play("one that broke off goes to the fallback", dir, 30, 90, true);
    play("length unknown: as before", dir, 30, 0, true);
    snprintf(bin, sizeof(bin), "%s/bin/ffmpeg", dir); remove(bin);
    snprintf(bin, sizeof(bin), "%s/bin", dir); rmdir(bin); rmdir(dir);
    expect("the whole track", 156, 0, 155.6, true);
    expect("broke off half way", 156, 0, 80, false);
    expect("nothing arrived at all", 156, 0, 0, false);
    expect("the rest after a seek", 185, 139, 46, true);
    expect("broke off after a seek", 185, 139, 10, false);
    expect("length unknown", 0, 0, 300, false);
    sanitize_local_proxy("http://127.0.0.1:38923", proxy, sizeof(proxy));
    if (strcmp(proxy, "http://127.0.0.1:38923") != 0) { printf("FAIL: proxy '%s'\n", proxy); failed = 1; }
    sanitize_local_proxy("http://127.0.0.1:1;reboot", proxy, sizeof(proxy));
    if (strcmp(proxy, "http://127.0.0.1:1") != 0) { printf("FAIL: proxy tail '%s'\n", proxy); failed = 1; }
    sanitize_local_proxy("http://example.com:80", proxy, sizeof(proxy));
    if (proxy[0] != '\0') { printf("FAIL: a foreign proxy passed\n"); failed = 1; }
    if (!failed) printf("OK\n");
    return failed;
}
