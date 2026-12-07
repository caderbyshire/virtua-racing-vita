#include <SDL3/SDL.h>
int main(void) { return SDL_GetVersion() > 0 ? 0 : 1; }
