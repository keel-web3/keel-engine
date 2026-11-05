/* Opt-in guest texture capture, called before xemu draws its HUD. */
static void keel_capture_texture(GLuint texture, bool flip)
{
    static unsigned long tick;
    static unsigned long long total_pixels;
    static const char *next;
    const char *frames = getenv("KEEL_XEMU_FRAMES");
    const char *dir = getenv("KEEL_XEMU_OUT");
    if (!frames || !dir) return;
    if (!next) next = frames;
    char *end;
    unsigned long wanted = strtoul(next, &end, 10);
    if (end == next || (*end && *end != ',')) exit(3);
    if (tick++ != wanted) return;
    GLint width = 0, height = 0;
    glBindTexture(GL_TEXTURE_2D, texture);
    glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_WIDTH, &width);
    glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_HEIGHT, &height);
    if (width < 1 || height < 1 || width > 4096 || height > 4096) exit(3);
    total_pixels += (unsigned long long)width * height;
    if (total_pixels > 268435456ULL) exit(3);
    size_t stride = (size_t)width * 4;
    unsigned char *pixels = malloc(stride * height);
    if (!pixels) exit(3);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
    if (glGetError() != GL_NO_ERROR) exit(3);
    char path[4096];
    if (snprintf(path, sizeof(path), "%s/frame-%lu.ppm", dir, wanted) >= sizeof(path)) exit(3);
    FILE *file = fopen(path, "wb");
    if (!file || fprintf(file, "P6\n%d %d\n255\n", width, height) < 0) exit(3);
    for (int y = 0; y < height; y++) {
        unsigned char *row = pixels + (flip ? y : height - 1 - y) * stride;
        for (int x = 0; x < width; x++) {
            if (fwrite(row + x * 4, 1, 3, file) != 3) exit(3);
        }
    }
    if (fclose(file)) exit(3);
    free(pixels);
    if (*end == ',') next = end + 1;
    else qemu_system_shutdown_request(SHUTDOWN_CAUSE_HOST_UI);
}
