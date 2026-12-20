/* nx_gles.h — мост кадров гостя → OpenGL ES 2.0/3.0 телефона.
 *
 * Хуки DirectDraw/D3D/OpenGL-презентации (NCX_HOOK_GFX_*) попадают сюда:
 * кадр в формате RGB565 («NCFB»-фреймбуфер движка) загружается в текстуру
 * и рисуется вершинным шейдером на экране устройства. Контекст EGL берётся
 * у приложения (ANativeWindow движка); символы GLES динамически загружаются
 * из libGLESv2.so, чтобы модуль собирался и на хост-тестах.
 */
#ifndef NX_GLES_H
#define NX_GLES_H

#include <stdint.h>

typedef struct {
    int w, h;            /* размер кадра */
    int tex;             /* id текстуры (0 — не создана) */
    int prog;            /* id шейдерной программы (0 — не создана) */
    int inited;          /* 1 — GLES доступен */
    uint32_t last_error; /* код ошибки GLES последнего кадра */
} ncx_gles_state_t;

/* Инициализация: dlopen libGLESv2, компиляция шейдера. 0 — ок, -1 — нет GLES. */
int ncx_gles_init(void);
void ncx_gles_shutdown(void);

/* Приём кадра rgb565 (w*h*2 байта) и вывод на экран. 0 — ок. */
int ncx_gles_present(const void *rgb565, int w, int h);

/* Заливка прямоугольника цветом (0xRRGGBB) — хук D3D Clear. */
int ncx_gles_fill(int x, int y, int w, int h, uint32_t rgb);

/* Блит исходника в прямоугольник (nearest). */
int ncx_gles_blit(const void *rgb565, int sw, int sh,
                  int dx, int dy, int dw, int dh);

/* Состояние для диагностики/JNI-статистики */
const ncx_gles_state_t *ncx_gles_state(void);

#endif /* NX_GLES_H */
