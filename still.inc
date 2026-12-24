    /* Only for the authenticated, single-output Direct desktop. */
    if (strcmp(req->path, "/api/still.png") == 0) {
        static pthread_mutex_t capture_lock = PTHREAD_MUTEX_INITIALIZER;
        if (!direct_cookie_auth || strcmp(req->method, "GET") != 0) {
            tailhttp_send_error(conn, 403, "Direct login required", NULL, true);
            return;
        }
        if (pthread_mutex_trylock(&capture_lock)) {
            tailhttp_send_error(conn, 503, "Capture busy", NULL, true);
            return;
        }
        const size_t limit = 16 * 1024 * 1024;
        unsigned char *png = malloc(limit);
        FILE *fp = png ? popen("/usr/bin/timeout 3 /usr/bin/grim -o HEADLESS-1 -l 2 -", "r") : NULL;
        size_t n = fp ? fread(png, 1, limit, fp) : 0;
        int result = fp ? pclose(fp) : -1;
        if (result == 0 && n && n < limit)
            tailhttp_send_bytes(conn, 200, "image/png", png, n,
                "Cache-Control: private, no-store\r\nCross-Origin-Resource-Policy: same-origin\r\n");
        else
            tailhttp_send_error(conn, 503, "Capture unavailable", NULL, true);
        free(png);
        pthread_mutex_unlock(&capture_lock);
        return;
    }
