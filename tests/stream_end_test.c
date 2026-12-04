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

int main(void) {
    char proxy[PROXY_MAX];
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
