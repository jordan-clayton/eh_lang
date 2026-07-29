#include <stdint.h>

// Don't try to link with these and call explicitly from Eh.
// These don't use the Eh stack conventions for functions.

// TODO: look into how to make this portable
// --> linux can just use pthread signmasks.

void __EhEnable() {}

void __EhDisable() {}
