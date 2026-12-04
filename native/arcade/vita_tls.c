#include <SDL3/SDL_stdinc.h>
#include <SDL3/SDL_thread.h>
#include <stdlib.h>
#include <string.h>

// GCC's ARM emutls descriptor has four pointer-sized fields. Its third field
// is writable and initially zero, as required for an SDL TLS key.
struct emutls_object {
    size_t size, alignment;
    SDL_TLSID key;
    const void *initial;
};

_Static_assert(sizeof(SDL_TLSID) == sizeof(void *), "Vita TLS key size");
_Static_assert(sizeof(struct emutls_object) == 4 * sizeof(void *), "ARM GCC TLS layout");

static void SDLCALL release_storage(void *address)
{
    SDL_aligned_free(address);
}

void *__wrap___emutls_get_address(struct emutls_object *object)
{
    void *address = SDL_GetTLS(&object->key);
    if (address) return address;

    size_t alignment = object->alignment < sizeof(void *) ? sizeof(void *) : object->alignment;
    address = SDL_aligned_alloc(alignment, object->size);
    if (!address) abort();
    if (object->initial) memcpy(address, object->initial, object->size);
    else memset(address, 0, object->size);
    if (!SDL_SetTLS(&object->key, address, release_storage)) {
        SDL_aligned_free(address);
        abort();
    }
    return address;
}
