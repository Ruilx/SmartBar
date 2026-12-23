#include <assert.h>

#include "../../src/core/key/factory_erase.h"

int main(void)
{
    factory_erase_t erase;
    factory_erase_init(&erase);
    factory_erase_enter(&erase, 100u);

    factory_erase_poll(&erase, 1u, 5099u);
    assert(factory_erase_is_waiting(&erase));
    factory_erase_poll(&erase, 1u, 5100u);
    assert(!factory_erase_is_waiting(&erase));

    factory_erase_enter(&erase, 100u);
    factory_erase_poll(&erase, 0u, 101u);
    assert(factory_erase_is_waiting(&erase));
    factory_erase_poll(&erase, 1u, 102u);
    factory_erase_poll(&erase, 1u, 5102u);
    assert(factory_erase_is_confirmed(&erase));

    factory_erase_init(&erase);
    factory_erase_enter(&erase, 200u);
    factory_erase_poll(&erase, 0u, 201u);
    factory_erase_poll(&erase, 1u, 202u);
    factory_erase_poll(&erase, 0u, 5100u);
    assert(!factory_erase_is_confirmed(&erase));
    assert(!factory_erase_is_waiting(&erase));

    return 0;
}
