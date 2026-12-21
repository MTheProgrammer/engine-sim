#include "../include/os_utilities.h"

#include "../include/path.h"

#include <SDL.h>

// The folder the executable is in.
dbasic::Path dbasic::GetModulePath() {
    char *base = SDL_GetBasePath();
    if (base == nullptr) return Path(".");

    const Path path = Path(base);
    SDL_free(base);

    return path;
}
