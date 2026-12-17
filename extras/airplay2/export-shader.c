/* SPDX-License-Identifier: LGPL-2.1-or-later */
#include <libplacebo/renderer.h>
#include "libplacebo/liveaction.h"

int main(int argc, char **argv)
{
    if (argc != 2 || (strcmp(argv[1], "balanced") && strcmp(argv[1], "quality")))
        return 2;
    size_t length;
    char *shader = BuildLiveActionShader(!strcmp(argv[1], "quality"), &length);
    if (!shader)
        return 1;
    bool ok = fwrite(shader, 1, length, stdout) == length && !fflush(stdout);
    free(shader);
    return !ok;
}
